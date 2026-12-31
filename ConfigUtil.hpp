#ifndef QUANTFABRIC_CONFIGUTIL_HPP
#define QUANTFABRIC_CONFIGUTIL_HPP
#include "TimeUtil.hpp"
#include "StringUtil.hpp"

#include <unordered_map>
#include <vector>
#include <string>
#include <exception>
#include <iostream>
#include <unordered_set>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>
#include <sys/stat.h>
#include "yaml-cpp/yaml.h"
#include "Util.hpp"
#include "PackMessage.hpp"

namespace ConfigUtil
{
using namespace std;

typedef std::pair<uint64_t, uint64_t> Int64TradingPeriod;

static YAML::Node LoadYamlFile(const char* path)
{
    struct CachedYaml
    {
        std::string Path;
        off_t Size = 0;
        timespec Modified = {};
        YAML::Node Root;
    };
    static thread_local CachedYaml cache;

    struct stat fileStat;
    if(stat(path, &fileStat) != 0)
    {
        return YAML::LoadFile(path);
    }

    if(cache.Path == path &&
       cache.Size == fileStat.st_size &&
       cache.Modified.tv_sec == fileStat.st_mtim.tv_sec &&
       cache.Modified.tv_nsec == fileStat.st_mtim.tv_nsec &&
       cache.Root)
    {
        return cache.Root;
    }

    YAML::Node root = YAML::LoadFile(path);
    cache.Path = path;
    cache.Size = fileStat.st_size;
    cache.Modified = fileStat.st_mtim;
    cache.Root = root;
    return root;
}

static bool ParseTimeOfDayMs(std::string_view value, uint64_t& milliseconds)
{
    char buffer[32];
    if(value.empty() || value.size() >= sizeof(buffer))
    {
        return false;
    }
    memcpy(buffer, value.data(), value.size());
    buffer[value.size()] = '\0';

    const char* time = strrchr(buffer, ' ');
    const char* cursor = time == NULL ? buffer : time + 1;
    unsigned int hour = 0;
    unsigned int minute = 0;
    unsigned int second = 0;
    int consumed = 0;
    if(sscanf(cursor, "%u:%u:%u%n", &hour, &minute, &second, &consumed) != 3)
    {
        return false;
    }
    cursor += consumed;

    uint64_t fractionMs = 0;
    int fractionDigits = 0;
    if(*cursor == '.')
    {
        ++cursor;
        while(*cursor >= '0' && *cursor <= '9')
        {
            if(fractionDigits < 3)
            {
                fractionMs = fractionMs * 10 + static_cast<uint64_t>(*cursor - '0');
                ++fractionDigits;
            }
            ++cursor;
        }
        while(fractionDigits < 3)
        {
            fractionMs *= 10;
            ++fractionDigits;
        }
    }

    if(*cursor != '\0' || hour >= 24 || minute >= 60 || second >= 60)
    {
        return false;
    }

    milliseconds = (static_cast<uint64_t>(hour) * 60 * 60 +
                    static_cast<uint64_t>(minute) * 60 + second) * 1000 + fractionMs;
    return true;
}

static bool GetTodayStartMs(uint64_t& milliseconds)
{
    const char* currentTime = TimeUtil::GetCurrentTimeSec();
    if(currentTime == NULL)
    {
        return false;
    }

    char buffer[32];
    memcpy(buffer, currentTime, 10);
    memcpy(buffer + 10, " 00:00:00", 9);
    buffer[19] = '\0';
    const unsigned long seconds = TimeUtil::GetTimeStamp(buffer);
    if(seconds == 0)
    {
        return false;
    }
    milliseconds = static_cast<uint64_t>(seconds) * 1000;
    return true;
}

static bool ParseTradingPeriod(std::string_view value, uint64_t dayStartMs, Int64TradingPeriod& period)
{
    const size_t separator = value.find('-');
    if(separator == std::string_view::npos)
    {
        return false;
    }

    uint64_t startMs = 0;
    uint64_t endMs = 0;
    if(!ParseTimeOfDayMs(value.substr(0, separator), startMs) ||
       !ParseTimeOfDayMs(value.substr(separator + 1), endMs))
    {
        return false;
    }

    const uint64_t start = dayStartMs + startMs;
    uint64_t end = dayStartMs + endMs;
    if(end < start)
    {
        end += 24ULL * 60 * 60 * 1000;
    }
    period.first = start;
    period.second = end;
    return true;
}

struct StrategyProperty
{
    std::string Name;
    std::string ExchangeID;
    std::string ConfigPath;
    std::vector<Int64TradingPeriod> SectionPeriod;
    unsigned int Interval = 0;
    unsigned int CloseTick = 0;
    std::string TickerListPath;
};

struct HFTraderConfig
{
    string XWatcherIP;
    int XWatcherPort = 0;
    string TradeServerIP;
    unsigned int TradeServerPort;
    string Broker;
    string BrokerID;
    string ExchangeID;
    unsigned int BusinessType = 0;
    string Product;
    string Account;
    string Password;
    string AppID;
    string AuthCode;
    bool QryFund = false;
    bool CancelAll = false;
    bool CloseToday = false;
    bool StrategyPositionCheck = false;
    string TickerListPath;
    string TraderAPIConfig;
    string APIErrorPath;
    string RiskDBPath;
    string RiskID;
    string CPUSET;
    bool AutoTrade = false;
    string FutureL2;
    string SSEIndex;
    string SSETickOrder;
    string SSETickTrade;
    string SSESnapShot;
    string SZEIndex;
    string SZETickOrder;
    string SZETickTrade;
    string SZESnapShot;
    std::vector<StrategyProperty> StrategyList;
};

static bool LoadHFTraderConfig(const char *yml, HFTraderConfig& ret, string& out)
{
    out.clear();
    if(yml == NULL)
    {
        out = "HFTrader config path is null";
        return false;
    }
    try
    {
        HFTraderConfig loaded{};
        YAML::Node config = LoadYamlFile(yml);
        YAML::Node sourceConfig = config["HFTraderConfig"];
        loaded.XWatcherIP = sourceConfig["XWatcherIP"].as<string>();
        loaded.XWatcherPort = sourceConfig["XWatcherPort"].as<int>();
        loaded.TradeServerIP = sourceConfig["TradeServerIP"].as<string>();
        loaded.TradeServerPort = sourceConfig["TradeServerPort"].as<unsigned int>();
        loaded.Broker = sourceConfig["Broker"].as<string>();
        loaded.BrokerID = sourceConfig["BrokerID"].as<string>();
        loaded.ExchangeID = sourceConfig["ExchangeID"].as<string>();
        loaded.BusinessType = sourceConfig["BusinessType"].as<unsigned int>();
        loaded.Product = sourceConfig["Product"].as<string>();
        loaded.Account = sourceConfig["Account"].as<string>();
        loaded.Password = sourceConfig["Password"].as<string>();
        loaded.AppID = sourceConfig["AppID"].as<string>();
        loaded.AuthCode = sourceConfig["AuthCode"].as<string>();
        loaded.QryFund = sourceConfig["QryFund"].as<bool>();
        loaded.CancelAll = sourceConfig["CancelAll"].as<bool>();
        loaded.CloseToday = sourceConfig["CloseToday"].as<bool>();
        loaded.StrategyPositionCheck = sourceConfig["StrategyPositionCheck"].as<bool>();
        loaded.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        loaded.TraderAPIConfig = sourceConfig["TraderAPIConfig"].as<string>();
        loaded.APIErrorPath = sourceConfig["APIErrorPath"].as<string>();
        loaded.RiskDBPath = sourceConfig["RiskDBPath"].as<string>();
        loaded.RiskID = sourceConfig["RiskID"].as<string>();
        loaded.CPUSET = sourceConfig["CPUSET"].as<string>();
        loaded.AutoTrade = sourceConfig["AutoTrade"].as<bool>();
        loaded.FutureL2 = sourceConfig["FutureL2"].as<string>();
        loaded.SSEIndex = sourceConfig["SSEIndex"].as<string>();
        loaded.SSETickOrder = sourceConfig["SSETickOrder"].as<string>();
        loaded.SSETickTrade = sourceConfig["SSETickTrade"].as<string>();
        loaded.SSESnapShot = sourceConfig["SSESnapShot"].as<string>();
        loaded.SZEIndex = sourceConfig["SZEIndex"].as<string>();
        loaded.SZETickOrder = sourceConfig["SZETickOrder"].as<string>();
        loaded.SZETickTrade = sourceConfig["SZETickTrade"].as<string>();
        loaded.SZESnapShot = sourceConfig["SZESnapShot"].as<string>();

        YAML::Node StrategyListNode = sourceConfig["StrategyList"];
        loaded.StrategyList.reserve(StrategyListNode.size());
        uint64_t dayStartMs = 0;
        if(StrategyListNode.size() > 0 && !GetTodayStartMs(dayStartMs))
        {
            out = "Failed to resolve current trading day";
            return false;
        }

        for (size_t i = 0; i < StrategyListNode.size(); ++i)
        {
            StrategyProperty Strategy{};
            YAML::Node StrategyPropertyNode = StrategyListNode[i];
            Strategy.Name = StrategyPropertyNode["Name"].as<string>();
            Strategy.ExchangeID = StrategyPropertyNode["ExchangeID"].as<string>();
            Strategy.ConfigPath = StrategyPropertyNode["ConfigPath"].as<string>();
            Strategy.Interval = StrategyPropertyNode["Interval"].as<unsigned int>();
            Strategy.CloseTick = StrategyPropertyNode["CloseTick"].as<unsigned int>();
            Strategy.TickerListPath = StrategyPropertyNode["TickerListPath"].as<string>();
            if(Strategy.Interval == 0)
            {
                out = "Strategy interval must be greater than zero";
                return false;
            }

            YAML::Node SectionPeriodNode = StrategyPropertyNode["ContinuousAuctionPeriod"];
            Strategy.SectionPeriod.reserve(SectionPeriodNode.size());
            for (size_t j = 0; j < SectionPeriodNode.size(); ++j)
            {
                const string periodText = SectionPeriodNode[j].as<string>();
                Int64TradingPeriod intPeriod;
                if(!ParseTradingPeriod(periodText, dayStartMs, intPeriod))
                {
                    out = "Invalid strategy trading period: " + periodText;
                    return false;
                }
                Strategy.SectionPeriod.push_back(intPeriod);
            }
            loaded.StrategyList.emplace_back(std::move(Strategy));
        }

        ret = std::move(loaded);
        return true;
    }
    catch(const std::exception& e)
    {
        out = e.what();
        return false;
    }
}

struct CTPMarketConfig
{
    string FrontAddr;
    string BrokerID;
    string Account;
    string Password;
    string TickerListPath;
    bool IsUsingUdp;
    bool IsMulticast;
    bool IsProductionMode;
};

static bool LoadCTPMarkeConfig(const char *yml, CTPMarketConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node ctpSourceConfig = config["CTPMarketConfig"];
        ret.FrontAddr = ctpSourceConfig["FrontAddr"].as<string>();
        ret.BrokerID = ctpSourceConfig["BrokerID"].as<string>();
        ret.Account = ctpSourceConfig["Account"].as<string>();
        ret.Password = ctpSourceConfig["Password"].as<string>();
        ret.TickerListPath = ctpSourceConfig["TickerListPath"].as<string>();
        ret.IsUsingUdp = ctpSourceConfig["IsUsingUdp"].as<bool>();
        ret.IsMulticast = ctpSourceConfig["IsMulticast"].as<bool>();
        ret.IsProductionMode = ctpSourceConfig["IsProductionMode"].as<bool>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct REMMarketConfig
{
    string Account;
    string Password;
    string FrontIP;
    unsigned int FrontPort;
    string MultiCastIP;
    unsigned int MultiCastPort;
    string LocalIP;
    unsigned int LocalPort;
    string TickerListPath;

};

static bool LoadREMMarkeConfig(const char *yml, REMMarketConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node remSourceConfig = config["REMMarketConfig"];
        ret.Account = remSourceConfig["Account"].as<string>();
        ret.Password = remSourceConfig["Password"].as<string>();
        ret.FrontIP = remSourceConfig["FrontIP"].as<string>();
        ret.FrontPort = remSourceConfig["FrontPort"].as<unsigned int>();
        ret.MultiCastIP = remSourceConfig["MultiCastIP"].as<string>();
        ret.MultiCastPort = remSourceConfig["MultiCastPort"].as<unsigned int>();
        ret.LocalIP = remSourceConfig["LocalIP"].as<string>();
        ret.LocalPort = remSourceConfig["LocalPort"].as<unsigned int>();
        ret.TickerListPath = remSourceConfig["TickerListPath"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct RawMarkeConfig
{
    string Source;
    string BinPath;
    string TickerListPath;
    string Device;
};

static bool LoadRawMarketConfig(const char *yml, RawMarkeConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node remSourceConfig = config["RawMarkeConfig"];
        ret.Source = remSourceConfig["Source"].as<string>();
        ret.BinPath = remSourceConfig["BinPath"].as<string>();
        ret.TickerListPath = remSourceConfig["TickerListPath"].as<string>();
        ret.Device = remSourceConfig["Device"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct CrawlerMarketConfig
{
    string Source;
    int TimeOut;
    string Script;
};

static bool LoadCrawlerMarketConfig(const char *yml, CrawlerMarketConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node SourceConfig = config["CrawlerMarketConfig"];
        ret.Source = SourceConfig["Source"].as<string>();
        ret.TimeOut = SourceConfig["TimeOut"].as<int>();
        ret.Script = SourceConfig["Script"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

typedef std::pair<std::string, std::string> TradingPeriod;
typedef std::pair<int, int> IntTradingPeriod;

struct MarketCenterConfig
{
    string ServerIP;
    int Port;
    string ExchangeID;
    unsigned int  BusinessType;
    bool ToMonitor;
    bool SaveData;
    bool Future;
    unsigned int TotalTick;
    string MarketServer;
    std::vector<int> CPUSET;
    unsigned int RecvTimeOut;
    std::string CallAuctionPeriod;
    std::vector<TradingPeriod> ContinuousAuctionPeriod;
    std::vector<IntTradingPeriod> IntContinuousAuctionPeriod;
    string TickerListPath;
    string APIConfig;
};

static bool LoadMarketCenterConfig(const char *yml, MarketCenterConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["MarketCenterConfig"];
        ret.ServerIP = sourceConfig["ServerIP"].as<string>();
        ret.Port = sourceConfig["Port"].as<int>();
        ret.ExchangeID = sourceConfig["ExchangeID"].as<string>();
        ret.BusinessType = sourceConfig["BusinessType"].as<unsigned int>();
        ret.ToMonitor = sourceConfig["ToMonitor"].as<bool>();
        ret.SaveData = sourceConfig["SaveData"].as<bool>();
        ret.Future = sourceConfig["Future"].as<bool>();
        ret.TotalTick = sourceConfig["TotalTick"].as<unsigned int>();
        ret.MarketServer = sourceConfig["MarketServer"].as<string>();
        std::string strCPU = sourceConfig["CPUSET"].as<string>();
        ret.CPUSET.clear();
        std::vector<std::string> vec;
        StringUtil::Split(strCPU, ",", vec);
        for(int i = 0; i < vec.size(); i++)
        {
            ret.CPUSET.push_back(atoi(vec.at(i).c_str()));
        }
        ret.RecvTimeOut = sourceConfig["RecvTimeOut"].as<unsigned int>();
        ret.CallAuctionPeriod = sourceConfig["CallAuctionPeriod"].as<string>();
        YAML::Node con_period = sourceConfig["ContinuousAuctionPeriod"];
        for (int j = 0; j < con_period.size(); ++j)
        {
            TradingPeriod period;
            vector<string> time_point;
            StringUtil::Split(con_period[j].as<string>(), "-", time_point);
            period.first = time_point[0];
            period.second = time_point[1];
            ret.ContinuousAuctionPeriod.push_back(period);
            // IntContinuousAuctionPeriod
            IntTradingPeriod int_period;
            int_period.first = TimeUtil::GetTimeStampMs(period.first.c_str());
            int_period.second = TimeUtil::GetTimeStampMs(period.second.c_str());
            ret.IntContinuousAuctionPeriod.push_back(int_period);
        }
        ret.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        ret.APIConfig = sourceConfig["APIConfig"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct TickerProperty
{
    int Index = 0;
    string Ticker;
    string ExchangeID;
    double PriceTick = 0.0;
    int MaxVolume = 0;
};

static bool LoadTickerList(const char *yml, std::vector<TickerProperty>& ret, string& out)
{
    out.clear();
    if(yml == NULL)
    {
        out = "Ticker list path is null";
        return false;
    }

    try
    {
        std::vector<TickerProperty> loaded;
        YAML::Node config = LoadYamlFile(yml);
        YAML::Node sourceConfig = config["TickerList"];
        loaded.reserve(sourceConfig.size());
        for (size_t j = 0; j < sourceConfig.size(); ++j)
        {
            TickerProperty item{};
            YAML::Node property = sourceConfig[j];
            item.Index = property["TickerIndex"].as<int>();
            item.Ticker = property["Ticker"].as<string>();
            item.ExchangeID = property["ExchangeID"].as<string>();
            item.PriceTick = property["PriceTick"].as<double>();
            item.MaxVolume = property["MaxVolume"].as<int>();
            loaded.emplace_back(std::move(item));
        }
        ret = std::move(loaded);
        return true;
    }
    catch(const std::exception& e)
    {
        out = e.what();
        return false;
    }
}

struct XTraderConfig
{
    string Product;
    string TradeServerIP;
    unsigned int TradeServerPort;
    string Broker;
    string BrokerID;
    string Account;
    int BusinessType;
    bool CloseToday;
    string Password;
    string AppID;
    string AuthCode;
    string Colo;
    string ServerIP;
    int Port;
    string OpenTime;
    string CloseTime;
    bool QryFund;
    bool CancelAll;
    std::vector<int> CPUSET;
    string TickerListPath;
    string ErrorPath;
    string RiskServerName;
    string OrderServerName;
    string TraderAPI;
    string TraderAPIConfig;
};

static bool LoadXTraderConfig(const char *yml, XTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XTraderConfig"];
        ret.Product = sourceConfig["Product"].as<string>();
        ret.TradeServerIP = sourceConfig["TradeServerIP"].as<string>();
        ret.TradeServerPort = sourceConfig["TradeServerPort"].as<unsigned int>();
        ret.Broker = sourceConfig["Broker"].as<string>();
        ret.BrokerID = sourceConfig["BrokerID"].as<string>();
        ret.BusinessType = sourceConfig["BusinessType"].as<int>();
        ret.CloseToday = sourceConfig["CloseToday"].as<bool>();
        ret.Account = sourceConfig["Account"].as<string>();
        ret.Password = sourceConfig["Password"].as<string>();
        ret.AppID = sourceConfig["AppID"].as<string>();
        ret.AuthCode = sourceConfig["AuthCode"].as<string>();
        ret.ServerIP = sourceConfig["ServerIP"].as<string>();
        ret.Port = sourceConfig["Port"].as<int>();
        ret.OpenTime = sourceConfig["OpenTime"].as<string>();
        ret.CloseTime = sourceConfig["CloseTime"].as<string>();
        ret.QryFund = sourceConfig["QryFund"].as<bool>();
        ret.CancelAll = sourceConfig["CancelAll"].as<bool>();
        std::string strCPU = sourceConfig["CPUSET"].as<string>();
        ret.CPUSET.clear();
        std::vector<std::string> vec;
        StringUtil::Split(strCPU, ",", vec);
        for(int i = 0; i < vec.size(); i++)
        {
            ret.CPUSET.push_back(atoi(vec.at(i).c_str()));
        }
        ret.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        ret.ErrorPath = sourceConfig["ErrorPath"].as<string>();
        ret.RiskServerName = sourceConfig["RiskServerName"].as<string>();
        ret.OrderServerName = sourceConfig["OrderServerName"].as<string>();
        ret.TraderAPI = sourceConfig["TraderAPI"].as<string>();
        ret.TraderAPIConfig = sourceConfig["TraderAPIConfig"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct REMTraderConfig
{
    string TradeServerIP;
    int TradeServerPort;
    int TradeServerUDPPort;
    string QueryServerIP;
    int QueryServerPort;
    string QuoteServerIP;
    int QuoteServerPort;
    string LocalTradeIP;
    int LocalTradeUDPPort;
    string EESTraderLibPath;
};

static bool LoadREMTraderConfig(const char *yml, REMTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["REMTraderConfig"];
        ret.TradeServerIP = sourceConfig["TradeServerIP"].as<string>();
        ret.TradeServerPort = sourceConfig["TradeServerPort"].as<int>();
        ret.TradeServerUDPPort = sourceConfig["TradeServerUDPPort"].as<int>();
        ret.QueryServerIP = sourceConfig["QueryServerIP"].as<string>();
        ret.QueryServerPort = sourceConfig["QueryServerPort"].as<int>();
        ret.QuoteServerIP = sourceConfig["QuoteServerIP"].as<string>();
        ret.QuoteServerPort = sourceConfig["QuoteServerPort"].as<int>();
        ret.LocalTradeIP = sourceConfig["LocalTradeIP"].as<string>();
        ret.LocalTradeUDPPort = sourceConfig["LocalTradeUDPPort"].as<int>();
        ret.EESTraderLibPath = sourceConfig["EESTraderLibPath"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct CTPTraderConfig
{
    string FrontAddr;
    bool IsProductionMode;
};

static bool LoadCTPTraderConfig(const char *yml, CTPTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["CTPTraderConfig"];
        ret.FrontAddr = sourceConfig["FrontAddr"].as<string>();
        ret.IsProductionMode = sourceConfig["IsProductionMode"].as<bool>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct YDTraderConfig
{
    string APIConfig;
};

static bool LoadYDTraderConfig(const char *yml, YDTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["YDTraderConfig"];
        ret.APIConfig = sourceConfig["APIConfig"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XTPTraderConfig
{
    string TradeServerIP;
    uint32_t TradeServerPort;
    uint32_t ClientID;
    std::string SoftwareKey;
    std::string LocalIP;
};

static bool LoadXTPTraderConfig(const char *yml, XTPTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XTPTraderConfig"];
        ret.TradeServerIP = sourceConfig["TradeServerIP"].as<string>();
        ret.TradeServerPort = sourceConfig["TradeServerPort"].as<uint32_t>();
        ret.ClientID = sourceConfig["ClientID"].as<uint32_t>();
        ret.SoftwareKey = sourceConfig["SoftwareKey"].as<string>();
        ret.LocalIP = sourceConfig["LocalIP"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}


struct ToraTraderConfig
{
    string FrontAddr;
    std::string ProductInfo;
    std::string TerminalInfo;
};

static bool LoadToraTraderConfig(const char *yml, ToraTraderConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["ToraTraderConfig"];
        ret.FrontAddr = sourceConfig["FrontAddr"].as<string>();
        ret.ProductInfo = sourceConfig["ProductInfo"].as<string>();
        ret.TerminalInfo = sourceConfig["TerminalInfo"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XRiskJudgeConfig
{
    string RiskServerName;
    string RiskID;
    string RiskDBPath;
    string XWatcherIP;
    int XWatcherPort;
    std::vector<int> CPUSET;
    string TickerListPath;
    bool StrategyPositionCheck;
};

static bool LoadXRiskJudgeConfig(const char *yml, XRiskJudgeConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XRiskJudgeConfig"];
        ret.RiskServerName = sourceConfig["RiskServerName"].as<string>();
        ret.RiskID = sourceConfig["RiskID"].as<string>();
        ret.RiskDBPath = sourceConfig["RiskDBPath"].as<string>();
        ret.XWatcherIP = sourceConfig["XWatcherIP"].as<string>();
        ret.XWatcherPort = sourceConfig["XWatcherPort"].as<int>();
        std::string strCPU = sourceConfig["CPUSET"].as<string>();
        ret.CPUSET.clear();
        std::vector<std::string> vec;
        StringUtil::Split(strCPU, ",", vec);
        for(int i = 0; i < vec.size(); i++)
        {
            ret.CPUSET.push_back(atoi(vec.at(i).c_str()));
        }
        ret.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        ret.StrategyPositionCheck = sourceConfig["StrategyPositionCheck"].as<bool>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XServerConfig
{
    string ServerIP;
    int Port;
    string OpenTime;
    string CloseTime;
    bool SnapShot;
    string BinPath;
    string UserDBPath;
    string AppCheckTime;
    string AppStatusStoreTime;
};

static bool LoadXServerConfig(const char *yml, XServerConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XServerConfig"];
        ret.ServerIP = sourceConfig["ServerIP"].as<string>();
        ret.Port = sourceConfig["Port"].as<int>();
        ret.OpenTime = sourceConfig["OpenTime"].as<string>();
        ret.CloseTime = sourceConfig["CloseTime"].as<string>();
        ret.SnapShot = sourceConfig["SnapShot"].as<bool>();
        ret.BinPath = sourceConfig["BinPath"].as<string>();
        ret.UserDBPath = sourceConfig["UserDBPath"].as<string>();
        ret.AppCheckTime = sourceConfig["AppCheckTime"].as<string>();
        ret.AppStatusStoreTime = sourceConfig["AppStatusStoreTime"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XWatcherConfig
{
    string ServerIP;
    int Port;
    string Colo;
    string OpenTime;
    string CloseTime;
    string XServerIP;
    int XServerPort;
    string Mount1;
    string Mount2;
};

static bool LoadXWatcherConfig(const char *yml, XWatcherConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XWatcherConfig"];
        ret.ServerIP = sourceConfig["ServerIP"].as<string>();
        ret.Port = sourceConfig["Port"].as<int>();
        ret.Colo = sourceConfig["Colo"].as<string>();
        ret.OpenTime = sourceConfig["OpenTime"].as<string>();
        ret.CloseTime = sourceConfig["CloseTime"].as<string>();
        ret.XServerIP = sourceConfig["XServerIP"].as<string>();
        ret.XServerPort = sourceConfig["XServerPort"].as<int>();
        ret.Mount1 = sourceConfig["Mount1"].as<string>();
        ret.Mount2 = sourceConfig["Mount2"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}


template<typename ErrorCodeMap>
static bool LoadError(const char *yml, ErrorCodeMap& ret, string& out)
{
    out.clear();
    if(yml == NULL)
    {
        out = "Error config path is null";
        return false;
    }

    try
    {
        ErrorCodeMap loaded;
        YAML::Node Config = LoadYamlFile(yml);
        YAML::Node errorConfig = Config["Error"];
        loaded.reserve(errorConfig.size());
        for (size_t i = 0; i < errorConfig.size(); ++i)
        {
            YAML::Node property = errorConfig[i];
            int code = property["Code"].as<int>();
            std::string des = property["Error"].as<string>();
            loaded.insert_or_assign(code, std::move(des));
        }
        ret = std::move(loaded);
        return true;
    }
    catch(const std::exception& e)
    {
        out = e.what();
        return false;
    }
}

struct OrderParameter
{
    string Account;
    string Ticker;
    string ExchangeID;
    int OrderType;
    int Direction;
    int Offset;
    double Price;
    int Volume;
    int TimeOut;
    int Count;
};

static bool LoadOrderParameter(const char *yml, OrderParameter& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node Config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = Config["OrderParameter"];
        ret.Account = sourceConfig["Account"].as<string>();
        ret.Ticker = sourceConfig["Ticker"].as<string>();
        ret.ExchangeID = sourceConfig["ExchangeID"].as<string>();
        ret.OrderType = sourceConfig["OrderType"].as<int>();
        ret.Direction = sourceConfig["Direction"].as<int>();
        ret.Offset = sourceConfig["Offset"].as<int>();
        ret.Price = sourceConfig["Price"].as<double>();
        ret.Volume = sourceConfig["Volume"].as<int>();
        ret.TimeOut = sourceConfig["TimeOut"].as<int>();
        ret.Count = sourceConfig["Count"].as<int>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XMonitorConfig
{
    string XServerIP;
    int XServerPort;
    string UserName;
    string PassWord;
    string StrategyPropertyPath;
};

static bool LoadXMonitorConfig(const char *yml, XMonitorConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node Config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = Config["XMonitorConfig"];
        ret.XServerIP = sourceConfig["XServerIP"].as<string>();
        ret.XServerPort = sourceConfig["XServerPort"].as<int>();
        ret.UserName = sourceConfig["UserName"].as<string>();
        ret.PassWord = sourceConfig["PassWord"].as<string>();
        ret.StrategyPropertyPath = sourceConfig["StrategyPropertyPath"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

struct XDataPlayerConfig
{
    string ServerIP;
    int Port;
    string MarketServer;
    string TickerListPath;
    bool BackTest;
    string MarketDataPath;
    int IntervalMS;
    string BeginDay;
    string EndDay;
};

static bool LoadXDataPlayerConfig(const char *yml, XDataPlayerConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XDataPlayerConfig"];
        ret.ServerIP = sourceConfig["ServerIP"].as<string>();
        ret.Port = sourceConfig["Port"].as<int>();
        ret.MarketServer = sourceConfig["MarketServer"].as<string>();
        ret.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        ret.BackTest = sourceConfig["BackTest"].as<bool>();
        ret.MarketDataPath = sourceConfig["MarketDataPath"].as<string>();
        ret.IntervalMS = sourceConfig["IntervalMS"].as<int>();
        ret.BeginDay = sourceConfig["BeginDay"].as<string>();
        ret.EndDay = sourceConfig["EndDay"].as<string>();
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}


static bool LoadStrategyProperty(const char *yml, unordered_map<int, string>& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        ret.clear();
        YAML::Node Config = YAML::LoadFile(yml);
        YAML::Node errorConfig = Config["StrategyList"];
        for (int i = 0; i < errorConfig.size(); ++i)
        {
            YAML::Node error = errorConfig[i];
            int code = error["EngineID"].as<int>();
            std::string strategy = error["Strategy"].as<string>();
            ret[code] = strategy;
        }
    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}


struct XQuantConfig
{
    string XWatcherIP;
    int XWatcherPort;
    string StrategyName;
    std::vector<std::string> AccountList;
    string TickerListPath;
    string MarketServerName;
    string OrderServerName;
    std::vector<int> CPUSET;
    int SlicePerSec;
    int SnapshotInterval;
    std::vector<int> KLineIntervals;
    std::vector<std::pair<std::string, std::string>> TradingSection;
};

static bool LoadXQuantConfig(const char *yml, XQuantConfig& ret, string& out)
{
    bool ok = true;
    try
    {
        out.clear();
        YAML::Node config = YAML::LoadFile(yml);
        YAML::Node sourceConfig = config["XQuantConfig"];
        ret.XWatcherIP = sourceConfig["XWatcherIP"].as<string>();
        ret.XWatcherPort = sourceConfig["XWatcherPort"].as<int>();
        ret.StrategyName = sourceConfig["StrategyName"].as<string>();
        std::string Accounts = sourceConfig["AccountList"].as<string>();
        StringUtil::Split(Accounts, ",", ret.AccountList);
        ret.TickerListPath = sourceConfig["TickerListPath"].as<string>();
        ret.MarketServerName = sourceConfig["MarketServerName"].as<string>();
        ret.OrderServerName = sourceConfig["OrderServerName"].as<string>();
        std::string strCPU = sourceConfig["CPUSET"].as<string>();
        ret.CPUSET.clear();
        std::vector<std::string> vec;
        StringUtil::Split(strCPU, ",", vec);
        for(int i = 0; i < vec.size(); i++)
        {
            ret.CPUSET.push_back(atoi(vec.at(i).c_str()));
        }

        ret.SlicePerSec = sourceConfig["SlicePerSec"].as<int>();
        ret.SnapshotInterval = sourceConfig["SnapshotInterval"].as<int>();
        std::string strKLineIntervals = sourceConfig["KLineIntervals"].as<string>();
        ret.KLineIntervals.clear();
        vec.clear();
        StringUtil::Split(strKLineIntervals, ",", vec);
        for(int i = 0; i < vec.size(); i++)
        {
            ret.KLineIntervals.push_back(atoi(vec.at(i).c_str()));
        }
        YAML::Node con_period = sourceConfig["TradingSection"];
        for (int j = 0; j < con_period.size(); ++j)
        {
            std::vector<string> time_point;
            StringUtil::Split(con_period[j].as<string>(), "-", time_point);
            std::pair<std::string, std::string> section;
            section.first = time_point[0];
            section.second = time_point[1];
            ret.TradingSection.push_back(section);
        }

    }
    catch(YAML::Exception& e)
    {
        out = e.what();
        ok = false;
    }
    return ok;
}

}

#endif // QUANTFABRIC_CONFIGUTIL_HPP
