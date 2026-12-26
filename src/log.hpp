#pragma once

#include "notify.hpp"
#include "usermsg.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <mutex>
#include <openssl/sha.h>
#include <shared_mutex>
#include <sstream>
#include <unordered_set>

inline thread_local bool t_suppressNotify = false;

struct ScopedNotifySuppression
{
	bool m_prev;
	ScopedNotifySuppression() : m_prev(t_suppressNotify) { t_suppressNotify = true; }
	~ScopedNotifySuppression() { t_suppressNotify = m_prev; }
};

class CLog
{
	inline static constexpr std::uint64_t kMaxLogBytes = 32ULL << 20;
	inline static constexpr std::uint64_t kFlushEveryBytes = 64ULL << 10;
	inline static constexpr size_t kMaxDedupEntries = 8192;

	std::ofstream ofstream;
	std::shared_mutex mutex;
	std::uint64_t m_bytesWritten = 0;
	std::uint64_t m_flushedAt = 0;

	Lang m_lang = Lang::English;
	Notify::NotifyThrottle m_notifyThrottle {};
	std::mutex m_notifyMu;

	std::unordered_set<std::string> dedupHist {};

	constexpr const char* logLvlToStr(LogLevel& lvl)
	{
		switch(lvl)
		{
			case LogLevel::Once:
				return "Once";
			case LogLevel::Debug:
				return "Debug";
			case LogLevel::Info:
				return "Info";
			case LogLevel::NotifyShort:
			case LogLevel::NotifyLong:
				return "Notify";
			case LogLevel::Warn:
				return "Warn";

			default:
				return "Unknown";
		}
	}

	template<typename ...Args>
	std::string formatMsg(const char* msg, Args... args)
	{
		char stackBuf[1024];
		const int n = snprintf(stackBuf, sizeof stackBuf, msg, args...);
		if (n < 0) return {};
		if (n < static_cast<int>(sizeof stackBuf)) return std::string(stackBuf, static_cast<size_t>(n));
		std::string formatted;
		formatted.resize(static_cast<size_t>(n) + 1);
		snprintf(formatted.data(), static_cast<size_t>(n) + 1, msg, args...);
		formatted.pop_back();
		return formatted;
	}

	bool dedupCheckLocked(LogLevel lvl, const char* text)
	{
		if (dedupHist.size() > kMaxDedupEntries) dedupHist.clear();
		const std::string key =
			std::string(logLvlToStr(lvl)) + "|" + text;
		auto [_, inserted] = dedupHist.emplace(key);
		return inserted;
	}

	void writeFormatted(LogLevel lvl, const char* text);
	void writeOnceFormatted(LogLevel lvl, const std::string& formatted);
	void writeLineLocked(LogLevel lvl, const char* text);
	void rotateLocked();

	template<typename ...Args>
	__attribute__((hot))
	void __log(LogLevel lvl, const char* msg, Args... args)
	{
		if (lvl < getMinLevel())
		{
			return;
		}
		char stackBuf[1024];
		const int n = snprintf(stackBuf, sizeof stackBuf, msg, args...);
		if (n < 0) return;
		if (n < static_cast<int>(sizeof stackBuf))
		{
			writeFormatted(lvl, stackBuf);
			return;
		}
		writeFormatted(lvl, formatMsg(msg, args...).c_str());
	}

public:
	std::string path;

	CLog(const char* path);
	~CLog();

	template<typename ...Args>
	constexpr void once(const char* msg, Args... args)
	{
		__log(LogLevel::Once, msg, args...);
	}

	template<typename ...Args>
	constexpr void debug(const char* msg, Args... args)
	{
		__log(LogLevel::Debug, msg, args...);
	}

	template<typename ...Args>
	constexpr void info(const char* msg, Args... args)
	{
		__log(LogLevel::Info, msg, args...);
	}

	template<typename ...Args>
	void infoOnce(const char* msg, Args... args)
	{
		if (LogLevel::Info < getMinLevel()) return;
		writeOnceFormatted(LogLevel::Info, formatMsg(msg, args...));
	}

	template<typename ...Args>
	void debugOnce(const char* msg, Args... args)
	{
		if (LogLevel::Debug < getMinLevel()) return;
		writeOnceFormatted(LogLevel::Debug, formatMsg(msg, args...));
	}

	template<typename ...Args>
	constexpr void notify(const char* msg, Args... args)
	{
		__log(LogLevel::NotifyShort, msg, args...);
	}

	template<typename ...Args>
	constexpr void notifyLong(const char* msg, Args... args)
	{
		__log(LogLevel::NotifyLong, msg, args...);
	}

	template<typename ...Args>
	constexpr void warn(const char* msg, Args... args)
	{
		__log(LogLevel::Warn, msg, args...);
	}

	void notifyUser(UserMsg msg, const std::string& detail = "");

	static LogLevel getMinLevel();
	static bool shouldNotify();
	static CLog* createDefaultLog();
};

extern std::unique_ptr<CLog> g_pLog;
