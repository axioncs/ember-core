// test_config_perms.cpp — drives the shipped permission helpers under a
// permissive umask and proves failures are observed rather than papered over.
// The contract lives in its own translation unit precisely so this links
// nothing else: no logging stack, no Steam, no protobufs.

#include "config_perms.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

	int g_pass = 0;
	int g_fail = 0;

	void check(const char* what, bool cond)
	{
		if (cond)
		{
			std::printf("ok   - %s\n", what);
			++g_pass;
		}
		else
		{
			std::printf("FAIL - %s\n", what);
			++g_fail;
		}
	}

	unsigned modeOf(const std::string& path)
	{
		struct stat st;
		if (stat(path.c_str(), &st) != 0) return 0xFFFFFFFFu;
		return static_cast<unsigned>(st.st_mode) & 07777u;
	}

	std::string mkScratch(const char* tag)
	{
		std::filesystem::path base = std::filesystem::temp_directory_path() /
		    ("ember-cfgperms-" + std::to_string(static_cast<long>(getpid())) + "-" + tag);
		std::filesystem::remove_all(base);
		std::filesystem::create_directories(base);
		return base.string();
	}

	std::string readAll(const std::string& path)
	{
		std::ifstream in(path, std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		return ss.str();
	}

}

int main()
{
	// Permissive on purpose: everything not explicitly tightened would
	// otherwise be group/world accessible.
	umask(0);

	const std::string dir = mkScratch("dir");
	const std::string dirPath = dir + "/config";
	check("baseline directory is permissive under umask 0",
	      std::filesystem::create_directories(dirPath) && (modeOf(dirPath) & 0077u) != 0u);

	check("makeDirOwnerOnly enforces owner-only", EmberConfigPerms::makeDirOwnerOnly(dirPath));
	check("directory mode is exactly 0700", modeOf(dirPath) == 0700u);

	const std::string filePath = dirPath + "/config.yaml";
	{
		std::ofstream f(filePath, std::ios::binary | std::ios::trunc);
		f << "Cloud: yes\n";
	}
	check("baseline file is permissive under umask 0", (modeOf(filePath) & 0077u) != 0u);
	check("hasGroupOrOtherBits detects exposure", EmberConfigPerms::hasGroupOrOtherBits(filePath));
	check("makeFileOwnerOnly enforces owner rw", EmberConfigPerms::makeFileOwnerOnly(filePath));
	check("file mode is exactly 0600", modeOf(filePath) == 0600u);
	check("exposure cleared", !EmberConfigPerms::hasGroupOrOtherBits(filePath));
	check("clean file needs no healing", !EmberConfigPerms::hasGroupOrOtherBits(filePath));

	// The atomic writer publishes an already owner-only file despite umask 0.
	const std::string atomicPath = dirPath + "/atomic.yaml";
	check("atomic write succeeds",
	      EmberConfigPerms::writeFileTextAtomicOwnerOnly(atomicPath, "repaired: yes\n"));
	check("atomic content published", readAll(atomicPath) == "repaired: yes\n");
	check("published file is 0600", modeOf(atomicPath) == 0600u);
	check("no temp residue", !std::filesystem::exists(atomicPath + ".emberheal.tmp"));

	// Failure paths are observed rather than papered over.
	check("tightening a missing file reports failure",
	      !EmberConfigPerms::makeFileOwnerOnly(dirPath + "/nope.yaml"));

	const std::string roDir = mkScratch("ro");
	const std::string roFile = roDir + "/keep.yaml";
	{
		std::ofstream f(roFile, std::ios::binary | std::ios::trunc);
		f << "original\n";
	}
	chmod(roDir.c_str(), 0555); // Owner cannot create inside: the temp never happens.
	check("atomic write fails when the temp cannot be created",
	      !EmberConfigPerms::writeFileTextAtomicOwnerOnly(roFile, "clobber\n"));
	chmod(roDir.c_str(), 0755);
	check("existing config survives the failed publish", readAll(roFile) == "original\n");
	check("failed publish left no temp residue",
	      !std::filesystem::exists(roFile + ".emberheal.tmp"));

	std::printf("== total: %d passed, %d failed ==\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}