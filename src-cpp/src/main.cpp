// SAI の C++ 分析エンジン。使い方: sai-engine <input.json> <output.json>
// 結果は output.json にだけ書き出す。失敗は終了コードと stderr のメッセージで返す。

#include <exception>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "sai/engine.hpp"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: sai-engine <input.json> <output.json>\n";
        return 2;
    }
    try {
        std::ifstream input(argv[1], std::ios::binary);
        if (!input) throw std::runtime_error("入力ファイルを開けません");
        const nlohmann::json result = sai::Run(nlohmann::json::parse(input));

        std::ofstream output(argv[2], std::ios::binary | std::ios::trunc);
        output << result.dump() << '\n';
        output.close();
        if (!output) throw std::runtime_error("出力ファイルへ書き込めません");
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
