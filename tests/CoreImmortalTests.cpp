//
//	CoreImmortalTests.cpp
//
//	プロセスの終了時に破棄されない置き場所（core/Immortal）のテスト。本体の終了処理
//	（vw_payload_shutdown）が、プロセスの終了時に破棄済みの静的変数へ代入して異常終了した
//	（issue #237）ので、**デストラクタが呼ばれないこと**をここで固定する。
//

#include "core/Immortal.h"

#include "TestFramework.h"

#include <cstdlib>
#include <string>

using HomeskzIfcImport::core::immortal;

namespace
{
	int gConstructed = 0;
	int gDestroyed = 0;

	struct Probe
	{
		Probe()
		{
			++gConstructed;
		}
		~Probe()
		{
			++gDestroyed;
		}
		Probe(const Probe&) = delete;
		Probe& operator=(const Probe&) = delete;
		Probe(Probe&&) = delete;
		Probe& operator=(Probe&&) = delete;

		std::string text;
	};

	struct OtherTag
	{
	};

	// 終了処理の最後に確かめる。atexit は登録の逆順に走るので、**置き場所を作るより先に**
	// 登録しておけば、置き場所のデストラクタが（誤って）登録されていた場合はその後に走る
	// ここで数が増えている。失敗は終了コードで知らせる（テストの集計はもう終わっている）。
	void checkNotDestroyedAtExit()
	{
		if (gDestroyed != 0)
			std::_Exit(1);
	}
} // namespace

TEST(immortal_is_not_destroyed_at_exit)
{
	CHECK_EQ(std::atexit(checkNotDestroyedAtExit), 0);
	Probe& probe = immortal<Probe>();
	probe.text = "a string long enough to live on the heap, not in the small buffer";
	CHECK_EQ(gConstructed, 1);
	CHECK_EQ(gDestroyed, 0);
}

TEST(immortal_returns_the_same_object)
{
	Probe& first = immortal<Probe>();
	Probe& second = immortal<Probe>();
	CHECK(&first == &second);
	CHECK_EQ(gConstructed, 1);
}

TEST(immortal_keeps_assignments)
{
	immortal<std::string>() = "kept";
	CHECK_EQ(immortal<std::string>(), std::string("kept"));
	immortal<std::string>() = std::string();
	CHECK(immortal<std::string>().empty());
}

TEST(immortal_tags_separate_objects_of_the_same_type)
{
	std::string& tagged = immortal<std::string, OtherTag>();
	tagged = "other";
	CHECK(&immortal<std::string>() != &tagged);
	CHECK_EQ(tagged, std::string("other"));
}

TEST_MAIN()
