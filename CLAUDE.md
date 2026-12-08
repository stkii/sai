# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Overview

SAI is a GUI-based analysis software designed for psychological research.
It allows users to perform data analysis through point-and-click operations without requiring command-line input.

## Mandatory Agent Rules

1. Clarify ambiguous instructions - If user intent is unclear or illogical, ask for confirmation before proceeding.
2. `<!impl>` directive - Direct code implementation allowed only when explicitly requested with this tag. Must clarify any ambiguities first.
3. `<!nocode>` directive - Do not edit code directly when this tag is present.
4. File/folder deletion - Must explain impact and get user consent before deleting.
5. After writing TypeScript, run `pnpm fixall`, `pnpm check`, and `pnpm ts` at the repo root to catch TypeScript errors. After writing Rust, run `cargo +nightly fmt`, `cargo clippy --fix`, and `cargo check` in `src-tauri/` to verify formatting, linting, and errors, then fix any issues found. After writing C++, build `src-cpp/` with CMake and run `ctest`, then fix any issues found.
6. `<!ref-docs>` directive - When user instructions include this tag, consult the documentation in `docs/llms-txt/` and base your opinions, code, or other work on that material.

## Coding Standard & Naming Conventions

- TypeScript
  - Use `interface` for object shapes unless a `type` is required (for example, unions, tuples, mapped types, or primitive aliases).
  - Do not use default exports. Always use named exports.
- Rust
  - Do not use `mod.rs`. Define modules in the `<name>.rs` format.
- C++
  - Always use `override` when overriding a function.
  - Always use `nullptr` instead of `NULL`.
  - Always use `using` type aliases instead of `typedef`.
  - Ensure exception safety with `noexcept`.
  - Prefer `constexpr` over `#define` whenever possible.
  - Prefer unnamed namespaces over `static`.
  - Do not use `int`, except for the standard `main` return type and its `argc` parameter.
  - Do not use `using namespace std`.
  - Do not include C standard library headers.
  - Do not include `bits/stdc++.h`.
  - Do not use C-style casts.
  - Do not use magic numbers.
  - Do not write overly long functions.
  - Do not use inheritance carelessly; consider composition instead.

## Dark Patterns Prohibited

### Silent Changes to Analysis Results

Do not implement fallbacks or logic that change a user's analysis results in a way the user did not intend, or without explicit notification.

Example: If `corr_use` is invalid, silently defaulting to `"all.obs"` alters the analysis without user awareness and is prohibited.

## Statistical Output Policy

Analysis results must match SPSS. Implement new analyses in the C++ engine (`src-cpp/`) and cover the resulting values with tests in `src-cpp/tests/`.

For methods that still run on R: when an R package's default differs from SPSS, choose the option that reproduces SPSS output (for example, `psych::describe(type = 2)` for skewness/kurtosis, `EFAtools::EFA(type = "SPSS")`), and cover the resulting values with tests in `src-r/tests/testthat/`.

This is a project-wide default, so do not annotate individual call sites with "to match SPSS" comments. When a comment is warranted, state the statistical reason itself (which estimator or formula, and how it differs from the package default) rather than the software being matched.

## Project-Specific Review Notes

- Power analysis results are intentionally not persisted in the analysis log. Treat this as the current product specification, not a defect, unless the user explicitly asks to change that behavior.

## Agent Communication Policy

- Thinking (internal reasoning, planning, notes) may be in Japanese or English.
- Conversation (responses to users, comments, explanations) must be in Japanese.
- Exception: Error messages and log excerpts may be quoted verbatim without translation.
