#ifndef UTILS_RISKDBMANAGER_HPP
#define UTILS_RISKDBMANAGER_HPP

#include <string>
#include <fmt/core.h>
#include "Singleton.hpp"
#include "FMTLogger.hpp"
#include "SQLiteManager.hpp"
#include "StringUtil.hpp"

namespace Utils
{

class RiskDBManager
{
    friend class Singleton<RiskDBManager>;
public:
    bool LoadDataBase(const std::string& dbPath, std::string& errorString)
    {
        m_DBManager = Singleton<SQLiteManager>::GetInstance();
        bool ret = m_DBManager->LoadDataBase(dbPath, errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::LoadDataBase failed, {}", errorString);
        }
        return ret;
    }

    bool UpdateRiskLimitTable(
        const std::string& sql, const std::string& op,
        sqlite3_callback cb, std::string& errorString)
    {
        errorString.clear();
        char errorBuffer[256] = {0};
        bool ret = m_DBManager->Execute(sql, cb, op, errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::UpdateRiskLimitTable failed, ErrorMsg:{} sql:{}", errorString, sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "ErrorMsg:{} SQL:{}", errorString, sql);
        }
        else
        {
            FMTLOG(fmtlog::DBG, "RiskDBManager::UpdateRiskLimitTable successed, sql:{}", sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "SQL:{}", sql);
        }
        errorString = errorBuffer;
        return ret;
    }

    bool QueryRiskLimit(sqlite3_callback cb, std::string& errorString)
    {
        const std::string sql = "SELECT * FROM RiskLimitTable;";
        bool ret = m_DBManager->Execute(sql, cb, "SELECT", errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::Select RiskLimitTable failed, {}", errorString);
        }
        return ret;
    }

    bool QueryPositionLimit(sqlite3_callback cb, std::string& errorString)
    {
        const std::string sql = "SELECT * FROM PositionLimitTable;";
        bool ret = m_DBManager->Execute(sql, cb, "SELECT", errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::Select PositionLimitTable failed, {}", errorString);
        }
        return ret;
    }

    bool UpdatePositionLimitTable(
        const std::string& sql, const std::string& op,
        sqlite3_callback cb, std::string& errorString)
    {
        errorString.clear();
        char errorBuffer[256] = {0};
        bool ret = m_DBManager->Execute(sql, cb, op, errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::UpdatePositionLimitTable failed, ErrorMsg:{} sql:{}", errorString, sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "ErrorMsg:{} SQL:{}", errorString, sql);
        }
        else
        {
            FMTLOG(fmtlog::DBG, "RiskDBManager::UpdatePositionLimitTable successed, sql:{}", sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "SQL:{}", sql);
        }
        errorString = errorBuffer;
        return ret;
    }

    bool QueryAccountLocked(sqlite3_callback cb, std::string& errorString)
    {
        const std::string sql = "SELECT * FROM AccountLockedTable;";
        bool ret = m_DBManager->Execute(sql, cb, "SELECT", errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::Select AccountLockedTable failed, {}", errorString);
        }
        return ret;
    }

    bool UpdateAccountLockedTable(
        const std::string& sql, const std::string& op,
        sqlite3_callback cb, std::string& errorString)
    {
        errorString.clear();
        char errorBuffer[256] = {0};
        bool ret = m_DBManager->Execute(sql, cb, op, errorString);
        if(!ret)
        {
            FMTLOG(fmtlog::WRN, "RiskDBManager::UpdateAccountLockedTable failed, ErrorMsg:{} sql:{}", errorString, sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "ErrorMsg:{} SQL:{}", errorString, sql);
        }
        else
        {
            FMTLOG(fmtlog::DBG, "RiskDBManager::UpdateAccountLockedTable successed, sql:{}", sql);
            StringUtil::FormatArgsToFixed(errorBuffer, sizeof(errorBuffer), "SQL:{}", sql);
        }
        errorString = errorBuffer;
        return ret;
    }

private:
    RiskDBManager() = default;
    RiskDBManager& operator=(const RiskDBManager&) = delete;
    RiskDBManager(const RiskDBManager&) = delete;

    SQLiteManager* m_DBManager = nullptr;
};

}

#endif // UTILS_RISKDBMANAGER_HPP
