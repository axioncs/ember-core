// SPDX-License-Identifier: AGPL-3.0-only
//
// A change number must never move backwards. rclone sync can restore an older
// `cn` from another machine; a later batch must not publish below it again.

#include "../src/feats/cloudstore.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

static int g_failures = 0;

#define CHECK(cond, msg)                                                     \
	do {                                                                     \
		if (!(cond)) { std::printf("FAIL: %s\n", msg); ++g_failures; }       \
		else         { std::printf("ok:   %s\n", msg); }                     \
	} while (0)

int main()
{
	const auto root = std::filesystem::temp_directory_path()
		/ ("ember-cloudstore-cn-" + std::to_string(::getpid()));
	std::filesystem::remove_all(root);

	constexpr uint32_t account = 710463858;
	constexpr uint32_t app = 504230;

	CloudStore::setChangeNumber(root, account, app, 7);
	CHECK(CloudStore::changeNumber(root, account, app) == 7, "baseline change number is stored");

	CHECK(!CloudStore::setChangeNumberIfNewer(root, account, app, 5),
	      "an older change number is refused");
	CHECK(CloudStore::changeNumber(root, account, app) == 7,
	      "the refused write leaves the stored number alone");

	CHECK(!CloudStore::setChangeNumberIfNewer(root, account, app, 7),
	      "an equal change number is refused");
	CHECK(CloudStore::changeNumber(root, account, app) == 7,
	      "an equal write leaves the stored number alone");

	CHECK(CloudStore::setChangeNumberIfNewer(root, account, app, 8),
	      "a newer change number is written");
	CHECK(CloudStore::changeNumber(root, account, app) == 8,
	      "the newer number is readable");

	constexpr uint32_t freshApp = 999;
	CHECK(CloudStore::changeNumber(root, account, freshApp) == 0,
	      "an app with no cn file starts at zero");
	CHECK(CloudStore::setChangeNumberIfNewer(root, account, freshApp, 1),
	      "the first batch on a fresh app publishes");
	CHECK(CloudStore::changeNumber(root, account, freshApp) == 1,
	      "the first batch's number is stored");

	const auto cnPath = root / std::to_string(account) / "999" / "cn";
	std::ofstream(cnPath, std::ios::binary) << "not-a-number";
	CHECK(CloudStore::changeNumber(root, account, freshApp) == 0,
	      "a corrupt cn file reads as zero, not as a huge number");
	CHECK(CloudStore::setChangeNumberIfNewer(root, account, freshApp, 3),
	      "a corrupt cn file can be repaired by a newer write");
	CHECK(CloudStore::changeNumber(root, account, freshApp) == 3,
	      "the repaired number is stored");

	std::filesystem::remove_all(root);

	std::printf(g_failures == 0 ? "\nALL PASS\n" : "\n%d FAILURE(S)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
