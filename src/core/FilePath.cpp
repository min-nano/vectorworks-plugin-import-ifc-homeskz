//
//	core/FilePath.cpp
//
//	UTF-8 のパス文字列の変換（core/FilePath.h）。
//	【SDK 非依存】ここでは VectorWorks SDK を include しない。
//

#include "core/FilePath.h"

namespace HomeskzIfcImport::core
{
	std::filesystem::path utf8Path(const std::string& utf8)
	{
		// char8_t の文字列から作ると、Windows でも ANSI コードページではなく UTF-8 として
		// 解釈される（C++20 で非推奨になった u8path の代わり）。
		return {std::u8string(utf8.begin(), utf8.end())};
	}
} // namespace HomeskzIfcImport::core
