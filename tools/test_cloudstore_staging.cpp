// SPDX-License-Identifier: AGPL-3.0-only
//
// An aborted cloud upload batch must not become visible to Steam or to rclone.
// Bytes are staged on PUT and only published by a successful batch commit.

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
		/ ("ember-cloudstore-staging-" + std::to_string(::getpid()));
	std::filesystem::remove_all(root);

	constexpr uint32_t account = 710463858;
	constexpr uint32_t app = 504230;
	const auto staging = root / std::to_string(account) / std::to_string(app) / ".ember" / "staging";

	CloudStore::Entry first, second;
	CHECK(CloudStore::stagePut(root, account, app, "0.celeste", "save-v1", first)
		== CloudStore::PutResult::Stored, "first save is staged");
	CHECK(CloudStore::stagePut(root, account, app, "settings.celeste", "settings-v1", second)
		== CloudStore::PutResult::Stored, "second save is staged");

	CHECK(CloudStore::list(root, account, app).empty(), "staged saves are not in the main manifest");
	std::string data;
	CHECK(!CloudStore::get(root, account, app, "0.celeste", data),
	      "a staged save cannot be read through the main store");

	CloudStore::Entry unchanged;
	CHECK(CloudStore::stagePut(root, account, app, "0.celeste", "save-v1", unchanged)
		== CloudStore::PutResult::Unchanged, "re-staging identical bytes is a no-op");

	size_t committed = 99;
	CHECK(CloudStore::commitStaged(root, account, app, committed), "a successful batch commits");
	CHECK(committed == 2, "both staged saves were published");
	CHECK(CloudStore::list(root, account, app).size() == 2, "the main manifest has both saves");
	CHECK(CloudStore::get(root, account, app, "0.celeste", data) && data == "save-v1",
	      "the first save is readable after commit");
	data.clear();
	CHECK(CloudStore::get(root, account, app, "settings.celeste", data) && data == "settings-v1",
	      "the second save is readable after commit");
	CHECK(!std::filesystem::exists(staging), "staging is cleared after commit");

	CloudStore::Entry aborted;
	CHECK(CloudStore::stagePut(root, account, app, "third.celeste", "save-v3", aborted)
		== CloudStore::PutResult::Stored, "a later batch stages a third save");
	CloudStore::discardStaged(root, account, app);
	CHECK(CloudStore::list(root, account, app).size() == 2,
	      "a discarded batch leaves the committed saves alone");
	std::string discarded;
	CHECK(!CloudStore::get(root, account, app, "third.celeste", discarded),
	      "a discarded save is not readable");
	CHECK(!std::filesystem::exists(staging), "a discarded batch removes its staging dir");

	committed = 99;
	CHECK(CloudStore::commitStaged(root, account, app, committed), "an empty commit is a no-op success");
	CHECK(committed == 0, "an empty commit publishes nothing");

	CloudStore::Entry corrupt;
	CHECK(CloudStore::stagePut(root, account, app, "broken.celeste", "damaged", corrupt)
		== CloudStore::PutResult::Stored, "a batch stages a save whose blob is damaged");
	const auto stagedBlob = staging / "blobs" / corrupt.sha;
	std::ofstream(stagedBlob, std::ios::binary | std::ios::trunc) << "tampered";
	committed = 99;
	CHECK(!CloudStore::commitStaged(root, account, app, committed),
	      "a corrupted staged blob refuses the commit");
	CHECK(CloudStore::list(root, account, app).size() == 2,
	      "a refused commit leaves the main manifest untouched");
	CHECK(std::filesystem::exists(staging), "a refused commit keeps staging for inspection");
	CloudStore::discardStaged(root, account, app);

	// A restart drops staging for every app, not just the one being synced.
	CloudStore::Entry other;
	CHECK(CloudStore::stagePut(root, account, 999, "leftovers.bin", "x", other)
		== CloudStore::PutResult::Stored, "another app has leftover staging");
	CloudStore::discardAllStaged(root);
	CHECK(!std::filesystem::exists(root / std::to_string(account) / "999" / ".ember" / "staging"),
	      "startup cleanup removes every app's staging dir");

	std::filesystem::remove_all(root);

	std::printf(g_failures == 0 ? "\nALL PASS\n" : "\n%d FAILURE(S)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
