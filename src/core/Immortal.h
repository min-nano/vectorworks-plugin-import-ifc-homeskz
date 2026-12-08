//
//	core/Immortal.h
//
//	プロセスの終了時に破棄されない静的な置き場所。
//
//	**本体（.vwpayload）の静的変数のうち、殻がプロセスの終了時に呼ぶ `vw_payload_shutdown` が
//	触れるものは、ここに置く。** 殻は本体を静的変数（`PayloadSession.cpp` の `ThePayload()`）で
//	保持し、そのデストラクタが本体をアンロードする——つまり `vw_payload_shutdown` を呼ぶ。
//	プロセスの終了では静的デストラクタが登録の逆順に走り、本体の静的変数は殻の静的変数より
//	後に作られるので**先に破棄される**。破棄済みの `std::string` へ代入すると解放済みの領域を
//	解放し直し、Vectorworks ごと異常終了する（mac で実際に起きた。issue #237）。
//
//	置き場所の領域はモジュールの静的領域にあり、デストラクタを持たない。本体をアンロードすると
//	領域ごと消えるので、アンロードの前（`vw_payload_shutdown`）に中身を空にしておけば何も
//	漏れない。
//

#pragma once

#include <array>
#include <cstddef>
#include <new>

namespace HomeskzIfcImport::core
{
	// 型 T の値を 1 つ、最初に呼ばれたときに作って返す。**デストラクタは呼ばれない。**
	// 型ごとに 1 つなので、同じ型の置き場所を 2 つ持ちたいときはタグの型で分ける。
	template <typename T, typename Tag = T> T& immortal()
	{
		alignas(T) static std::array<std::byte, sizeof(T)> storage{};
		static T* const object = ::new (static_cast<void*>(storage.data())) T();
		return *object;
	}
} // namespace HomeskzIfcImport::core
