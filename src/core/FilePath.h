//
//	core/FilePath.h
//
//	**UTF-8 のパス文字列をファイルシステムのパスへ変換する。** プラグインの中でパスは UTF-8 の
//	`std::string` で受け渡す（SDK の TXString の `operator const char*`・CLI の引数）。
//	ファイルを開くときは必ずこの関数を通し、`std::ifstream` / `std::ofstream` に `std::string`
//	を直接渡さない。
//
//	【なぜ】Windows の標準ライブラリは `std::string` のパスを**システムの ANSI コードページ**
//	（日本語の Windows なら CP932）で解釈するので、UTF-8 のまま渡すと日本語などの非 ASCII を
//	含むパスを開けない（CLI の `ifc_summary` が `伏図次郎【2階】.ifc` を `ifc_missing` で拒んだ。
//	同じファイルを ASCII のパスへ複製すると開けた）。`std::filesystem::path` を `char8_t` の
//	文字列から作ると、どの OS でも UTF-8 として解釈される。mac は元から UTF-8 なので変わらない。
//
//	【SDK 非依存】core/ は VectorWorks SDK を include しない。
//

#pragma once

#include <filesystem>
#include <string>

namespace HomeskzIfcImport::core
{
	// UTF-8 のパス文字列をファイルシステムのパスにする。
	std::filesystem::path utf8Path(const std::string& utf8);
} // namespace HomeskzIfcImport::core
