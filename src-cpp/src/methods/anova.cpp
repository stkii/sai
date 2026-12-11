#include "sai/methods/anova.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "sai/common/format.hpp"
#include "sai/common/report.hpp"
#include "sai/stats/anova_between.hpp"
#include "sai/stats/anova_within.hpp"
#include "sai/stats/distribution.hpp"

namespace sai {
namespace {

using nlohmann::json;

constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();
constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
// 被験者間デザインで、要因の数に加えて最低限必要な観測の数
constexpr std::size_t kExtraCases = 2;
constexpr std::size_t kMinSubjects = 2;
constexpr const char* kSignificanceNote = "*** p < .001, ** p < .01, * p < .05";
constexpr const char* kNotAvailable = "—";
// 誤差の平方和が、効果と誤差の合計のこの割合以下なら、丸め誤差だけとみなして F 値を作らない
constexpr double kNoiseRatio = 1e-12;

struct Request {
    bool within = false;
    bool wide = false;
    // 長い形式の従属変数と被験者 ID の列名
    std::string dependent;
    std::string subject;
    // 長い形式の要因。ワイド形式では被験者内要因の名前 1 つ
    std::vector<std::string> factors;
    // ワイド形式の、条件に対応する列
    std::vector<std::string> conditions;
};

// 列の添字。使わないものは空 / kNone。
struct Columns {
    std::size_t dependent = kNone;
    std::size_t subject = kNone;
    std::vector<std::size_t> factors;
    std::vector<std::size_t> conditions;
};

std::string ParseName(const json& options, const char* key) {
    const auto found = options.find(key);
    if (found == options.end() || found->is_null()) return "";
    if (!found->is_string()) throw std::runtime_error(std::string("文字列ではないオプション: ") + key);
    return found->get<std::string>();
}

// 文字列 1 つか、文字列の配列。
std::vector<std::string> ParseNames(const json& options, const char* key) {
    const auto found = options.find(key);
    if (found == options.end() || found->is_null()) return {};
    if (found->is_string()) return {found->get<std::string>()};
    if (!found->is_array()) throw std::runtime_error(std::string("列名の指定が不正です: ") + key);
    std::vector<std::string> names;
    for (const auto& item : *found) {
        if (!item.is_string()) throw std::runtime_error(std::string("列名の指定が不正です: ") + key);
        names.push_back(item.get<std::string>());
    }
    return names;
}

void RejectDuplicates(const std::vector<std::string>& names, const char* what) {
    std::set<std::string> seen;
    for (const auto& name : names) {
        if (!seen.insert(name).second) {
            throw std::runtime_error(std::string(what) + "に同じ列が重複しています: " + name);
        }
    }
}

Request ParseWide(Request request, const json& options) {
    request.conditions = ParseNames(options, "conditions");
    request.factors = {ParseName(options, "factorName")};
    if (request.conditions.size() < 2) {
        throw std::runtime_error("ワイド形式では条件に対応する列を2つ以上指定してください");
    }
    if (request.factors[0].empty()) throw std::runtime_error("被験者内要因の名前が指定されていません");
    RejectDuplicates(request.conditions, "条件");
    return request;
}

Request ParseLong(Request request, const json& options) {
    request.dependent = ParseName(options, "dependent");
    request.factors = ParseNames(options, "factors");
    if (request.dependent.empty()) throw std::runtime_error("従属変数が指定されていません");
    if (request.factors.empty()) throw std::runtime_error("要因が指定されていません");
    if (request.within) {
        request.subject = ParseName(options, "subject");
        if (request.subject.empty()) {
            throw std::runtime_error("反復測定では被験者ID列の指定が必要です");
        }
    }
    return request;
}

Request ParseRequest(const json& options) {
    const std::string design = ParseChoice(options, "design", "between");
    if (design != "between" && design != "within") {
        throw std::runtime_error("未対応のデザイン: " + design);
    }
    const std::string layout = ParseChoice(options, "dataLayout", "long");
    if (layout != "long" && layout != "wide") {
        throw std::runtime_error("未対応のデータ形式: " + layout);
    }
    Request request;
    request.within = design == "within";
    request.wide = layout == "wide";
    if (request.wide && !request.within) {
        throw std::runtime_error("ワイド形式は反復測定デザインでのみ指定できます");
    }
    return request.wide ? ParseWide(std::move(request), options)
                        : ParseLong(std::move(request), options);
}

std::size_t FindColumn(const std::vector<std::string>& headers, const std::string& name) {
    const auto found = std::find(headers.begin(), headers.end(), name);
    return found == headers.end() ? kNone : static_cast<std::size_t>(found - headers.begin());
}

Columns ResolveColumns(const Request& request, const std::vector<std::string>& headers) {
    Columns columns;
    if (request.wide) {
        for (const auto& name : request.conditions) {
            const std::size_t index = FindColumn(headers, name);
            if (index == kNone) {
                throw std::runtime_error("条件の列 '" + name + "' がデータにありません");
            }
            columns.conditions.push_back(index);
        }
        return columns;
    }
    columns.dependent = FindColumn(headers, request.dependent);
    if (columns.dependent == kNone) {
        throw std::runtime_error("従属変数 '" + request.dependent + "' がデータにありません");
    }
    for (const auto& name : request.factors) {
        const std::size_t index = FindColumn(headers, name);
        if (index == kNone) throw std::runtime_error("要因 '" + name + "' がデータにありません");
        columns.factors.push_back(index);
    }
    if (request.within) {
        columns.subject = FindColumn(headers, request.subject);
        if (columns.subject == kNone) {
            throw std::runtime_error("被験者ID列 '" + request.subject + "' がデータにありません");
        }
    }
    std::vector<std::string> roles = request.factors;
    roles.push_back(request.dependent);
    if (request.within) roles.push_back(request.subject);
    if (std::set<std::string>(roles.begin(), roles.end()).size() != roles.size()) {
        throw std::runtime_error("従属変数・要因・被験者IDには、それぞれ異なる列を指定してください");
    }
    return columns;
}

// 数値として読む列。長い形式は従属変数、ワイド形式は条件の列。
std::vector<NumericColumn> MeasureColumns(const Request& request, const Columns& columns,
                                          const Rows& rows) {
    std::vector<NumericColumn> measures;
    if (request.wide) {
        for (std::size_t k = 0; k < columns.conditions.size(); ++k) {
            measures.push_back(ToNumericColumn(request.conditions[k], rows, columns.conditions[k]));
        }
    } else {
        measures.push_back(ToNumericColumn(request.dependent, rows, columns.dependent));
    }
    return measures;
}

// 要因・被験者 ID のセル。値がない・空白だけのセルは欠測。水準名は空白を含めてそのまま使う。
std::optional<std::string> LabelAt(const Rows& rows, std::size_t i, std::size_t j) {
    if (j >= rows[i].size() || !rows[i][j]) return std::nullopt;
    const std::string& value = *rows[i][j];
    const bool blank = std::all_of(value.begin(), value.end(), [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    });
    if (blank) return std::nullopt;
    return value;
}

struct Coded {
    std::vector<std::size_t> codes;
    std::size_t levels = 0;
};

// 水準を辞書順に数え、各ラベルの番号 (0 始まり) を返す。
Coded Encode(const std::vector<std::string>& labels) {
    std::map<std::string, std::size_t> order;
    for (const auto& label : labels) order.emplace(label, 0);
    std::size_t next = 0;
    for (auto& entry : order) entry.second = next++;
    Coded coded;
    coded.levels = order.size();
    coded.codes.reserve(labels.size());
    for (const auto& label : labels) coded.codes.push_back(order.at(label));
    return coded;
}

std::string Join(const std::vector<std::string>& names, const std::vector<std::size_t>& indices,
                 const char* separator) {
    std::string joined;
    for (const std::size_t i : indices) joined += (joined.empty() ? "" : separator) + names[i];
    return joined;
}

std::string Count(std::size_t value) { return std::to_string(value); }

std::string Num(double value) { return std::isnan(value) ? kNotAvailable : FormatNumber(value); }

std::string PValue(double p) { return std::isnan(p) ? kNotAvailable : FormatP(p) + Stars(p); }

// 誤差が丸め誤差の範囲 (0 を含む) のとき、F 値は意味を持たない。
bool ErrorIsNoise(double sum_of_squares, double error_sum_of_squares) {
    return !(error_sum_of_squares > kNoiseRatio * (sum_of_squares + error_sum_of_squares));
}

// 平均平方、F 値、p 値。F 値は、誤差に自由度と、丸め誤差を超える大きさがあるときだけ定義される。
struct Statistic {
    double mean_square = kMissing;
    double f = kMissing;
    double p = kMissing;
};

Statistic Compare(double sum_of_squares, double df, double error_sum_of_squares, double error_df) {
    Statistic s;
    if (!(df > 0)) return s;
    s.mean_square = sum_of_squares / df;
    if (!(error_df > 0) || ErrorIsNoise(sum_of_squares, error_sum_of_squares)) return s;
    s.f = s.mean_square / (error_sum_of_squares / error_df);
    s.p = distribution::UpperF(s.f, df, error_df);
    return s;
}

double MeanSquare(double sum_of_squares, double df) {
    return df > 0 ? sum_of_squares / df : kMissing;
}

json Table(json headers, json rows) {
    return {{"headers", std::move(headers)}, {"rows", std::move(rows)}, {"note", kSignificanceNote}};
}

json Section(const char* title, json table) { return {{"title", title}, {"table", std::move(table)}}; }

// ---- 被験者間 ----

std::string BetweenNotes(const anova::BetweenFit& fit, const std::vector<std::string>& names) {
    const bool noise = fit.error_df > 0 &&
                       std::any_of(fit.effects.begin(), fit.effects.end(), [&](const auto& e) {
                           return e.df > 0 &&
                                  ErrorIsNoise(e.sum_of_squares, fit.error_sum_of_squares);
                       });
    std::string untestable;
    for (const auto& effect : fit.effects) {
        if (effect.df > 0) continue;
        untestable += (untestable.empty() ? "" : ", ") + Join(names, effect.factors, ":");
    }
    return MergeNotes({
        fit.empty_cells == 0
            ? ""
            : "要因の組み合わせに観測のないセルが" + Count(fit.empty_cells) +
                  "個あるため、自由度は推定できる範囲に減ります",
        untestable.empty() ? "" : "検定できない効果 (自由度 0): " + untestable,
        fit.error_df == 0 ? "誤差の自由度が0のため、F値とp値は計算できません"
        : noise ? "誤差の平均平方が0 (丸め誤差の範囲を含む) のため、F値とp値は計算できません"
                : "",
    });
}

json BetweenTable(const anova::BetweenFit& fit, const std::vector<std::string>& names) {
    const double error_mean_square =
        MeanSquare(fit.error_sum_of_squares, static_cast<double>(fit.error_df));
    json rows = json::array();
    const double error_df = static_cast<double>(fit.error_df);
    for (const auto& effect : fit.effects) {
        const double df = static_cast<double>(effect.df);
        const Statistic s = Compare(effect.sum_of_squares, df, fit.error_sum_of_squares, error_df);
        rows.push_back({Join(names, effect.factors, ":"), Num(df), Num(effect.sum_of_squares),
                        Num(s.mean_square), Num(s.f), PValue(s.p)});
    }
    rows.push_back({"誤差", Num(error_df), Num(fit.error_sum_of_squares), Num(error_mean_square),
                    kNotAvailable, kNotAvailable});
    return Table({"項", "Df", "平方和", "平均平方", "F値", "p値"}, std::move(rows));
}

json RunBetween(const Request& request, const Columns& columns, const Rows& rows,
                const std::string& coercion) {
    const NumericColumn dependent = ToNumericColumn(request.dependent, rows, columns.dependent);
    std::vector<std::vector<std::string>> labels(columns.factors.size());
    std::vector<double> y;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (std::isnan(dependent.values[i])) continue;
        std::vector<std::string> row;
        for (const std::size_t j : columns.factors) {
            const auto label = LabelAt(rows, i, j);
            if (!label) break;
            row.push_back(*label);
        }
        if (row.size() != columns.factors.size()) continue;
        for (std::size_t f = 0; f < row.size(); ++f) labels[f].push_back(row[f]);
        y.push_back(dependent.values[i]);
    }
    if (y.size() < request.factors.size() + kExtraCases) {
        throw std::runtime_error("有効な観測が不足しています");
    }

    std::vector<anova::Factor> factors;
    for (const auto& column : labels) {
        const Coded coded = Encode(column);
        factors.push_back({coded.codes, coded.levels});
    }
    const anova::BetweenFit fit = anova::FitBetween(factors, y);
    json result = {
        {"sections", json::array({Section("分散分析表", BetweenTable(fit, request.factors))})},
        {"n", y.size()}};
    const std::string note = MergeNotes(
        {ListwiseNote(rows.size() - y.size()), coercion,
         BetweenNotes(fit, request.factors)});
    if (!note.empty()) result["n_note"] = note;
    return result;
}

// ---- 反復測定 ----

// 被験者 × 条件の測定値。条件の並びは FitWithin の規約 (最初の要因が最も遅く変わる)。
struct Repeated {
    std::vector<std::vector<double>> scores;
    std::vector<std::size_t> levels;
    // 総観測数 (被験者数 × 条件数)
    std::size_t observations = 0;
    // 除外や数値化など、準備の段階で起きたことの注記
    std::string note;
};

std::string ConditionLabel(const std::vector<std::string>& names,
                           const std::vector<std::string>& values) {
    std::string label;
    for (std::size_t f = 0; f < names.size(); ++f) {
        label += (label.empty() ? "" : ", ") + names[f] + "=" + values[f];
    }
    return label;
}

// 水準の組み合わせの番号 (最初の要因が最も遅く変わる)
std::size_t CellIndex(const std::vector<std::size_t>& codes, const std::vector<std::size_t>& levels) {
    std::size_t cell = 0;
    for (std::size_t f = 0; f < codes.size(); ++f) cell = cell * levels[f] + codes[f];
    return cell;
}

struct LongObservations {
    std::vector<std::string> subjects;
    std::vector<std::vector<std::string>> labels;  // 観測 × 要因
    std::vector<double> y;
};

// 従属変数・要因・被験者 ID がすべてそろった観測だけを集める。
LongObservations CollectLong(const Request& request, const Columns& columns, const Rows& rows) {
    const NumericColumn dependent = ToNumericColumn(request.dependent, rows, columns.dependent);
    LongObservations kept;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (std::isnan(dependent.values[i])) continue;
        const auto subject = LabelAt(rows, i, columns.subject);
        if (!subject) continue;
        std::vector<std::string> row;
        for (const std::size_t j : columns.factors) {
            const auto label = LabelAt(rows, i, j);
            if (!label) break;
            row.push_back(*label);
        }
        if (row.size() != columns.factors.size()) continue;
        kept.subjects.push_back(*subject);
        kept.labels.push_back(std::move(row));
        kept.y.push_back(dependent.values[i]);
    }
    return kept;
}

std::vector<std::size_t> LevelCounts(const LongObservations& kept, const Request& request,
                                     std::vector<std::vector<std::size_t>>& codes) {
    std::vector<std::size_t> levels;
    for (std::size_t f = 0; f < request.factors.size(); ++f) {
        std::vector<std::string> column;
        for (const auto& row : kept.labels) column.push_back(row[f]);
        const Coded coded = Encode(column);
        if (coded.levels < 2) {
            throw std::runtime_error("被験者内要因 '" + request.factors[f] + "' の水準が2つ未満です");
        }
        levels.push_back(coded.levels);
        for (std::size_t i = 0; i < column.size(); ++i) codes[i].push_back(coded.codes[i]);
    }
    return levels;
}

Repeated PrepareLong(const Request& request, const Columns& columns, const Rows& rows) {
    const LongObservations kept = CollectLong(request, columns, rows);
    std::vector<std::vector<std::size_t>> codes(kept.y.size());
    Repeated repeated;
    repeated.levels = LevelCounts(kept, request, codes);
    std::size_t conditions = 1;
    for (const std::size_t count : repeated.levels) conditions *= count;

    // 被験者ごとに条件へ割り当てる。1 つの条件に 2 件以上あっても平均などはとらずに止める。
    std::map<std::string, std::vector<double>> by_subject;
    for (std::size_t i = 0; i < kept.y.size(); ++i) {
        auto& cells = by_subject.try_emplace(kept.subjects[i], conditions, kMissing).first->second;
        double& cell = cells[CellIndex(codes[i], repeated.levels)];
        if (!std::isnan(cell)) {
            throw std::runtime_error(
                "被験者 '" + kept.subjects[i] + "' の条件 (" +
                ConditionLabel(request.factors, kept.labels[i]) +
                ") に観測が2件以上あります。反復測定では、被験者ごとに条件ごと1件の観測が必要です");
        }
        cell = kept.y[i];
    }

    std::size_t incomplete_subjects = 0;
    for (auto& [subject, cells] : by_subject) {
        if (std::any_of(cells.begin(), cells.end(), [](double v) { return std::isnan(v); })) {
            ++incomplete_subjects;
            continue;
        }
        repeated.scores.push_back(std::move(cells));
    }
    repeated.observations = repeated.scores.size() * conditions;
    repeated.note = MergeNotes({
        ListwiseNote(rows.size() - kept.y.size()),
        incomplete_subjects == 0
            ? ""
            : "条件の観測が揃っていない被験者" + Count(incomplete_subjects) + "人 (" +
                  Count(kept.y.size() - repeated.observations) +
                  "件の観測) は、反復測定の計画から外れるため除外しました",
    });
    return repeated;
}

Repeated PrepareWide(const std::vector<NumericColumn>& measures, std::size_t row_count) {
    Repeated repeated;
    repeated.levels = {measures.size()};
    for (std::size_t i = 0; i < row_count; ++i) {
        std::vector<double> scores;
        for (const auto& column : measures) scores.push_back(column.values[i]);
        if (std::any_of(scores.begin(), scores.end(), [](double v) { return std::isnan(v); })) continue;
        repeated.scores.push_back(std::move(scores));
    }
    repeated.observations = repeated.scores.size() * measures.size();
    // 1 条件でも欠けた被験者は、行ではなく被験者単位で除く。
    repeated.note = MergeNotes(
        {"ワイド形式のため、各行を1人の被験者として扱いました (" + Count(repeated.scores.size()) +
             "人 × " + Count(measures.size()) + "条件)",
         ListwiseNote(row_count * measures.size() - repeated.observations)});
    return repeated;
}

const char* const kCorrections[] = {"Greenhouse–Geisser", "Huynh–Feldt", "下限"};

double Epsilon(const anova::WithinEffect& effect, std::size_t correction) {
    switch (correction) {
        case 0: return effect.epsilon_greenhouse_geisser;
        case 1: return effect.epsilon_huynh_feldt;
        default: return effect.epsilon_lower_bound;
    }
}

std::string StratumLabel(const anova::WithinEffect& effect, const std::vector<std::string>& names) {
    return "被験者内 (" + Join(names, effect.factors, " × ") + ")";
}

json WithinTable(const anova::WithinFit& fit, const std::vector<std::string>& names) {
    json rows = json::array();
    const double subject_df = static_cast<double>(fit.subject_df);
    rows.push_back({"被験者間", "誤差", Num(subject_df), Num(fit.subject_sum_of_squares),
                    Num(MeanSquare(fit.subject_sum_of_squares, subject_df)), kNotAvailable,
                    kNotAvailable});
    for (const auto& effect : fit.effects) {
        const double df = static_cast<double>(effect.df);
        const double error_df = static_cast<double>(effect.error_df);
        const double error_ms = MeanSquare(effect.error_sum_of_squares, error_df);
        const Statistic s =
            Compare(effect.sum_of_squares, df, effect.error_sum_of_squares, error_df);
        const std::string stratum = StratumLabel(effect, names);
        rows.push_back({stratum, Join(names, effect.factors, ":"), Num(df), Num(effect.sum_of_squares),
                        Num(s.mean_square), Num(s.f), PValue(s.p)});
        rows.push_back({stratum, "誤差", Num(error_df), Num(effect.error_sum_of_squares),
                        Num(error_ms), kNotAvailable, kNotAvailable});
    }
    return Table({"層", "項", "Df", "平方和", "平均平方", "F値", "p値"}, std::move(rows));
}

json SphericityTable(const anova::WithinFit& fit, const std::vector<std::string>& names) {
    json rows = json::array();
    for (const auto& effect : fit.effects) {
        rows.push_back({Join(names, effect.factors, ":"), Num(effect.mauchly_w),
                        Num(effect.chi_square), Count(effect.chi_square_df),
                        PValue(effect.mauchly_p), Num(effect.epsilon_greenhouse_geisser),
                        Num(effect.epsilon_huynh_feldt), Num(effect.epsilon_lower_bound)});
    }
    return Table({"項", "Mauchly の W", "近似カイ2乗", "Df", "p値", "ε (Greenhouse–Geisser)",
                  "ε (Huynh–Feldt)", "ε (下限)"},
                 std::move(rows));
}

// 自由度を ε 倍して検定し直した表。平方和と F 値は変わらず、自由度、平均平方、p 値が変わる。
json CorrectionTable(const anova::WithinFit& fit, const std::vector<std::string>& names) {
    json rows = json::array();
    for (const auto& effect : fit.effects) {
        const std::string stratum = StratumLabel(effect, names);
        const double d = static_cast<double>(effect.df);
        const double error_d = static_cast<double>(effect.error_df);
        const double f = Compare(effect.sum_of_squares, d, effect.error_sum_of_squares, error_d).f;
        for (std::size_t c = 0; c < std::size(kCorrections); ++c) {
            const double epsilon = Epsilon(effect, c);
            const double df = epsilon * d;
            const double p = std::isnan(f) || std::isnan(epsilon)
                                 ? kMissing
                                 : distribution::UpperF(f, df, epsilon * error_d);
            rows.push_back({stratum, Join(names, effect.factors, ":"), kCorrections[c], Num(df),
                            Num(effect.sum_of_squares), Num(MeanSquare(effect.sum_of_squares, df)),
                            Num(f), PValue(p)});
        }
        for (std::size_t c = 0; c < std::size(kCorrections); ++c) {
            const double epsilon = Epsilon(effect, c);
            const double df = epsilon * error_d;
            rows.push_back({stratum, "誤差", kCorrections[c], Num(df),
                            Num(effect.error_sum_of_squares),
                            Num(MeanSquare(effect.error_sum_of_squares, df)), kNotAvailable,
                            kNotAvailable});
        }
    }
    return Table({"層", "項", "補正", "Df", "平方和", "平均平方", "F値", "p値"}, std::move(rows));
}

std::string WithinNotes(const anova::WithinFit& fit) {
    const bool no_test = std::any_of(fit.effects.begin(), fit.effects.end(), [](const auto& e) {
        return e.chi_square_df > 0 && std::isnan(e.mauchly_w);
    });
    const bool no_epsilon = std::any_of(fit.effects.begin(), fit.effects.end(), [](const auto& e) {
        return std::isnan(e.epsilon_huynh_feldt) || std::isnan(e.epsilon_greenhouse_geisser);
    });
    const bool no_f = std::any_of(fit.effects.begin(), fit.effects.end(), [](const auto& e) {
        return ErrorIsNoise(e.sum_of_squares, e.error_sum_of_squares);
    });
    return MergeNotes({
        no_test ? "被験者数が少ない、または条件間の相関が完全なため、球面性の検定を計算できない効果があります"
                : "",
        no_epsilon ? "ε を計算できない効果があります" : "",
        no_f ? "誤差の平方和が0 (丸め誤差の範囲を含む) の効果は、F値とp値を計算できません" : "",
    });
}

json RunWithin(const Request& request, const Columns& columns, const Rows& rows,
               const std::vector<NumericColumn>& measures, const std::string& coercion) {
    const Repeated repeated = request.wide ? PrepareWide(measures, rows.size())
                                           : PrepareLong(request, columns, rows);
    if (repeated.scores.size() < kMinSubjects) {
        throw std::runtime_error(
            "有効な観測が不足しています (条件の観測が揃った被験者が2人以上必要です)");
    }
    const anova::WithinFit fit = anova::FitWithin(repeated.scores, repeated.levels);
    const std::vector<std::string>& names = request.factors;

    json result = {
        {"sections",
         json::array({Section("分散分析表 (反復測定)", WithinTable(fit, names)),
                      Section("球面性の検定 (反復測定)", SphericityTable(fit, names)),
                      Section("自由度の補正 (反復測定)", CorrectionTable(fit, names))})},
        {"n", repeated.observations}};
    const std::string note = MergeNotes(
        {"反復測定デザインのため、サンプルサイズは総観測数 (被験者数 × 条件数) です",
         repeated.note, coercion, WithinNotes(fit)});
    result["n_note"] = note;
    return result;
}

}  // namespace

nlohmann::json RunAnova(const std::vector<std::string>& headers, const Rows& rows,
                        const nlohmann::json& options_input) {
    const json options = OptionsObject(options_input);
    const Request request = ParseRequest(options);
    const Columns columns = ResolveColumns(request, headers);
    const std::vector<NumericColumn> measures = MeasureColumns(request, columns, rows);
    const std::string coercion = CoercionNote(measures);
    try {
        return request.within ? RunWithin(request, columns, rows, measures, coercion)
                              : RunBetween(request, columns, rows, coercion);
    } catch (const std::exception& e) {
        // 数値化の失敗は後続のエラーの原因になりうるため、メッセージに添える。
        throw std::runtime_error(MergeNotes({e.what(), coercion}));
    }
}

}  // namespace sai
