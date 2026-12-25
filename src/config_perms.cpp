#include "config_perms.hpp"

#include <filesystem>
#include <fstream>

namespace EmberConfigPerms {

namespace {

	bool tighten(const std::string& path, std::filesystem::perms perms)
	{
		// The replace option clears every bit outside the requested ones,
		// including setuid/setgid/sticky: owner-only means owner-only.
		std::error_code ec;
		std::filesystem::permissions(path, perms,
		    std::filesystem::perm_options::replace, ec);
		return !ec;
	}

}

bool makeDirOwnerOnly(const std::string& path)
{
	return tighten(path, std::filesystem::perms::owner_all);
}

bool makeFileOwnerOnly(const std::string& path)
{
	return tighten(path,
	    std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
}

bool hasGroupOrOtherBits(const std::string& path)
{
	std::error_code ec;
	const auto status = std::filesystem::status(path, ec);
	if (ec) return false;
	const auto exposed = status.permissions() & ~std::filesystem::perms::owner_all;
	return exposed != std::filesystem::perms::none;
}

bool writeFileTextAtomicOwnerOnly(const std::string& path, const std::string& text)
{
	const std::string tmp = path + ".emberheal.tmp";
	{
		std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
		if (!f.is_open()) return false;
		f << text;
		f.flush();
		if (!f.good())
		{
			f.close();
			std::filesystem::remove(tmp);
			return false;
		}
	}
	// Enforce before publishing: if the temp file cannot be tightened to
	// owner-only, it is removed and the failure is reported. Renaming an
	// unelevated-but-unverified file would publish whatever the umask gave.
	if (!makeFileOwnerOnly(tmp))
	{
		std::filesystem::remove(tmp);
		return false;
	}
	std::error_code ec;
	std::filesystem::rename(tmp, path, ec);
	if (ec)
	{
		std::filesystem::remove(tmp, ec);
		return false;
	}
	return true;
}

}