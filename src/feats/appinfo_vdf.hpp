

#pragma once

#include <cstdint>
#ifdef APPINFO_VDF_TESTING
#include <functional>
#endif
#include <string>
#include <unordered_set>
#include <vector>

#include "synthmark.hpp"

namespace AppInfoVdf
{
	struct MetadataApp
	{
		uint32_t appid = 0;
		uint32_t changeNumber = 0;
		std::string sha;
		std::string wireBuffer;
	};
	using MetadataCommitGuard = bool (*)(void*) noexcept;

	std::string findExistingPath();

	// The current client stores appinfo in appcache/appinfo/appinfo_NN.vdf
	// shards instead of the monolithic appinfo.vdf. Returned so callers can
	// tell "client moved the cache" apart from "no cache at all".
	std::string findShardedCacheDir();

	bool injectApp(const std::string& path,
	               uint32_t appid,
	               uint32_t changeNumber,
	               const std::string& sha,
	               const std::string& wireBuffer);

	int injectAllCached(const std::string& path);

	int injectCachedApps(const std::string& path,
	                     const std::unordered_set<uint32_t>& requestedApps);

	int injectValidatedMetadataApps(
		const std::string& path,
		const std::vector<MetadataApp>& metadataApps);

	int injectValidatedMetadataAppsGuarded(
		const std::string& path,
		const std::vector<MetadataApp>& metadataApps,
		void* context,
		MetadataCommitGuard guard);

#ifdef APPINFO_VDF_TESTING
	void setBeforeScopedPublishHook(std::function<void()> hook);
#endif
}
