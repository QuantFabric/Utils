#ifndef PACKMESSAGE_HPP
#define PACKMESSAGE_HPP
#include <cstdint>
#include <string>
#include <stdint.h>


namespace Message
{

#define MESSAGE_FUTUREMARKET           "FutureMarket"
#define MESSAGE_STOCKMARKET            "StockMarket"
#define MESSAGE_SPOTMARKET             "SpotMarket"
#define MESSAGE_ORDERSTATUS            "OrderStatus"
#define MESSAGE_ACCOUNTFUND            "AccountFund"
#define MESSAGE_ACCOUNTPOSITION        "AccountPosition"
#define MESSAGE_EVENTLOG               "EventLog"
#define MESSAGE_COLOSTATUS             "ColoStatus"
#define MESSAGE_APPSTATUS              "AppStatus"
#define MESSAGE_RISKREPORT             "RiskReport"
#define MESSAGE_LIST                   "FutureMarket|StockMarket|SpotMarket|OrderStatus|AccountFund|AccountPosition|EventLog|ColoStatus|AppStatus|RiskReport"

#define PLUGIN_MARKET            "Market"
#define PLUGIN_ORDERMANAGER      "OrderManager"
#define PLUGIN_EVENTLOG          "EventLog"
#define PLUGIN_MONITOR           "Monitor"
#define PLUGIN_RISKJUDGE         "RiskJudge"
#define PLUGIN_FUTUREANALYSIS    "FutureAnalysis"
#define PLUGIN_STOCKANALYSIS     "StockAnalysis"
#define PLUGIN_PERMISSION        "Permission"

#define PLUGIN_LIST             "Market|OrderManager|EventLog|Monitor|RiskJudge|FutureAnalysis|StockAnalysis|Permission"


enum EExchange
{
    SSE = 100,
    SZE = 101,
    CFFEX = 102,
    SHFE = 103,
    DCE = 104,
    ZCZE = 105,
    INE = 106, 
    BSE = 107,
    GFEX = 108,
};

struct TFutureMarketData
{
    char Colo[16];
    char Broker[16];
    char Ticker[20]; // 商品组合合约长度可能大于16字节
    uint8_t ExchangeID;
    int32_t LastTick;
    int32_t Tick;
    char TradingDay[16];
    char ActionDay[16];
    int64_t UpdateTime;
    int32_t MillSec;
    double LastPrice;
    int32_t Volume;
    double Turnover;
    double OpenPrice;
    double ClosePrice;
    double PreClosePrice;
    double SettlementPrice;
    double PreSettlementPrice;
    double OpenInterest;
    double PreOpenInterest;
    double CurrDelta;
    double PreDelta;
    double HighestPrice;
    double LowestPrice;
    double UpperLimitPrice;
    double LowerLimitPrice;
    double AveragePrice;
    double BidPrice1;
    int32_t BidVolume1;
    double AskPrice1;
    int32_t AskVolume1;
    double BidPrice2;
    int32_t BidVolume2;
    double AskPrice2;
    int32_t AskVolume2;
    double BidPrice3;
    int32_t BidVolume3;
    double AskPrice3;
    int32_t AskVolume3;
    double BidPrice4;
    int32_t BidVolume4;
    double AskPrice4;
    int32_t AskVolume4;
    double BidPrice5;
    int32_t BidVolume5;
    double AskPrice5;
    int32_t AskVolume5;
    int32_t ErrorID;
    uint64_t RecvMarketTime;  
};

typedef TFutureMarketData TSpotMarketData;

struct TStockMarketData
{
    char Colo[16];
    char Broker[16];
    char Ticker[20]; // 商品组合合约长度可能大于16字节
    char ExchangeID[16];
    int32_t LastTick;
    int32_t Tick;
    char UpdateTime[32];
    int32_t MillSec;
    double LastPrice;
    int32_t Volume;
    double Turnover;
    double PreSettlementPrice;
    double PreClosePrice;
    double OpenInterest;
    double OpenPrice;
    double HighestPrice;
    double LowestPrice;
    double UpperLimitPrice;
    double LowerLimitPrice;
    double BidPrice[10];
    int32_t BidVolume[10];
    double AskPrice[10];
    int32_t AskVolume[10];
    int32_t ErrorID;
    char RecvLocalTime[32];
};

static bool Check(TFutureMarketData& data)
{
    bool ret = true;
    if(data.LastPrice > 1e15)
    {
        data.LastPrice = 0;
        ret = false;
    }
    if(data.Turnover > 1e15)
    {
        data.Turnover = 0;
        ret = false;
    }
    if(data.Volume == 0)
    {
        ret = false;
    }
    if(data.OpenPrice > 1e15)
    {
        data.OpenPrice = 0;
        ret = false;
    }
    if(data.SettlementPrice > 1e15)
    {
        data.SettlementPrice = 0;
    }
    if(data.PreSettlementPrice > 1e15)
    {
        data.PreSettlementPrice = 0;
    }
    if(data.ClosePrice > 1e15)
    {
        data.ClosePrice = 0;
    }
    if(data.PreClosePrice > 1e15)
    {
        data.PreClosePrice = 0;
    }
    if(data.OpenInterest > 1e15)
    {
        data.OpenInterest = 0;
    }
    if(data.PreOpenInterest > 1e15)
    {
        data.PreOpenInterest = 0;
    }
    if(data.CurrDelta > 1e15)
    {
        data.CurrDelta = 0;
    }
    if(data.PreDelta > 1e15)
    {
        data.PreDelta = 0;
    }
    if(data.HighestPrice > 1e15)
    {
        data.HighestPrice = 0;
    }
    if(data.LowestPrice > 1e15)
    {
        data.LowestPrice = 0;
    }
    if(data.UpperLimitPrice > 1e15)
    {
        data.UpperLimitPrice = 0;
    }
    if(data.LowerLimitPrice > 1e15)
    {
        data.LowerLimitPrice = 0;
    }
    if(data.AveragePrice > 1e15)
    {
        data.AveragePrice = 0;
    }
    if(data.BidPrice1 > 1e15) data.BidPrice1 = 0;
    if(data.BidPrice2 > 1e15) data.BidPrice2 = 0;
    if(data.BidPrice3 > 1e15) data.BidPrice3 = 0;
    if(data.BidPrice4 > 1e15) data.BidPrice4 = 0;
    if(data.BidPrice5 > 1e15) data.BidPrice5 = 0;
    if(data.AskPrice1 > 1e15) data.AskPrice1 = 0;
    if(data.AskPrice2 > 1e15) data.AskPrice2 = 0;
    if(data.AskPrice3 > 1e15) data.AskPrice3 = 0;
    if(data.AskPrice4 > 1e15) data.AskPrice4 = 0;
    if(data.AskPrice5 > 1e15) data.AskPrice5 = 0;
    return ret;
}


struct PriceLevel
{
    double Price;
    double Volume;
};


struct TSSEHeader
{
    uint32_t SeqNum;
    uint8_t MsgType;
    uint16_t MsgLen;
    uint8_t ExchangeID;
    uint16_t Year;
    uint8_t Month;
    uint8_t Day;
    uint32_t SendTime;
    uint8_t CategoryID;
    uint32_t MsgSeqID;
    uint8_t SeqLostFlag; // 1=有丢包，0=没有丢包
};

struct TSSEIndex
{
    TSSEHeader Header;
    uint32_t QuoteUpdateTime;
    char Symbol[9];
    uint8_t SecuType; // 0=指数， 10=其他
    double PrevClose;
    double OpenPrice;
    double TotalValue;
    double HighPrice;
    double LowPrice;
    double LastPrice;
    double TotalVolume;
    double ClosePrice;
    uint64_t RecvMarketTime;
};

struct TSSETickOrder
{
    TSSEHeader Header;
    uint32_t OrderIndex;
    uint32_t ChannelID;
    char Symbol[9];
    uint32_t OrderTime;
    uint8_t OrderType;
    int64_t OrderNo;
    double OrderPrice;
    double Balance;
    uint8_t OrderBSFlag;
    uint64_t BizIndex;
    uint64_t RecvMarketTime;
};

struct TSSETickTrade
{
    TSSEHeader Header;
    uint32_t TradeIndex;
    uint32_t ChannelID;
    char Symbol[9];
    uint32_t TradeTime;
    double TradePrice;
    double TradeVolume;
    double TradeValue;
    uint64_t TradeBuyNo;
    uint64_t TradeSellNo;
    uint8_t TradeBSFlag;
    uint64_t BizIndex;
    uint64_t RecvMarketTime;
};

struct TSSESnapShot
{
    TSSEHeader Header;
    uint32_t QuoteUpdateTime;
    char Symbol[9];
    uint8_t SecuType; 
    uint8_t DataType;
    double PrevClose;
    double OpenPrice;
    double HighPrice;
    double LowPrice;
    double LastPrice;
    double ClosePrice;
    uint8_t InstrumentStatus;
    uint8_t TradingStatus;
    uint32_t TradesNumber;
    double TotalVolume;
    double TotalValue;
    double TotalBidQty;
    double WeightedAvgBidPx;
    double TotalAskQty;
    double WeightedAvgAskPx;
    uint32_t YieldToMaturity;
    uint8_t BidDepth;
    uint8_t AskDepth;
    PriceLevel Bids[10];
    PriceLevel Asks[10];
    uint64_t RecvMarketTime;
};

struct TSZEHeader
{
    uint32_t SeqNum;
    uint8_t MsgType;
    uint8_t SecuType;
    uint8_t SubSecuType;
    char Symbol[9];
    uint8_t ExchangeID;
    uint64_t QuoteUpdateTime;
    uint16_t ChannelNo;
    int64_t SequenceNum;
    int32_t MDStreamID;
};

struct TSZEIndex
{
    TSZEHeader Header;
    int64_t TradesNumber;
    double TotalVolume;
    double TotolValue;
    double LastPrice;
    double PrevClose;
    double OpenPrice;
    double HighPrice;
    double LowPrice;
    double ClosePrice;
    uint64_t RecvMarketTime;
};

struct TSZETickOrder
{
    TSZEHeader Header;
    double Price;
    double Volume;
    char Side;
    char OrderType;
    uint64_t RecvMarketTime;
};

struct TSZETickTrade
{
    TSZEHeader Header;
    uint64_t TradeBuyNo;
    uint64_t TradeSellNo;
    double TradePrice;
    double TradeVolume;
    char ExecType;
    uint64_t RecvMarketTime;
};

struct TSZESnapShot
{
    TSZEHeader Header;
    uint8_t TradingPhaseCode;
    uint64_t TradesNumber;
    double TotalVolume;
    double TotalValue;
    double PrevClose;
    double LastPrice;
    double OpenPrice;
    double HighPrice;
    double LowPrice;
    double ClosePrice;
    double TotalBidWVP;
    double TotalBidQty;
    double TotalAskWVP;
    double TotalAskQty;
    double LPV;
    double IOPV;
    double UpperLimitPrice;
    double LowerLimitPrice;
    double OpenInterest;
    PriceLevel Bids[10];
    PriceLevel Asks[10];
    uint64_t RecvMarketTime;
};

struct TOrderBook
{
    char Ticker[20];
    uint64_t Tick;
    double LastPrice;
    int64_t Volume;
    double Turnover;
    int64_t TotalTrades;
    double BidPrice[10];
    int BidVolume[10];
    double AskPrice[10];
    int AskVolume[10];
    uint64_t UpdateTime;
    uint64_t RecvMarketTime;
};

struct TTest
{
   char Account[16];
   char Content[800]; 
};

enum ELoginStatus
{
    ELOGIN_PREPARED = 1, // 尚未登录
    ELOGIN_CONNECTED = 2, // 已连接正在登录
    ELOGIN_SUCCESSED = 3, // 登录成功
    ELOGIN_FAILED = 4, // 登录失败，或者已经断开连接
};

enum EClientType
{
    EXTRADER = 1,
    EXMONITOR = 2,
    EXMARKETCENTER = 3,
    EXRISKJUDGE = 4,
    EXWATCHER = 5, 
    EXQUANT = 6,
    EHFTRADER = 7,
    EXDATAPLAYER = 8,
};

struct TLoginRequest
{
    uint8_t ClientType;
    char Colo[16];
    char Account[16];
    char PassWord[16];
    char Operation[16];
    char Role[16];
    char Plugins[400];
    char Messages[400];
    char UUID[32];
};

enum EPermissionOperation
{
    EUSER_ADD = 1,
    EUSER_UPDATE = 2,
    EUSER_DELETE = 3
};

struct TLoginResponse
{
    uint8_t ClientType;
    uint8_t Operation;
    char Colo[16];
    char Account[16];
    char PassWord[16];
    char Role[16];
    char Plugins[400];
    char Messages[400];
    char UpdateTime[32];
    int32_t ErrorID;
    char ErrorMsg[64];
};

enum EBusinessType
{
    ESTOCK = 1,
    ECREDIT = 2,
    EFUTURE = 3,
    ESPOT = 4,
};

enum EOrderType
{
    EFAK = 1,
    EFOK = 2,
    ELIMIT = 3,
    EMARKET = 4,
};

enum EOrderDirection
{
    EBUY = 1,
    ESELL = 2,
    EREVERSE_REPO = 3, // 国债逆回购申购
    ESUBSCRIPTION = 4, // 新股、新债申购
    EALLOTMENT = 5, // 配股配债认购
    ECOLLATERAL_TRANSFER_IN = 6, // 担保品转入
    ECOLLATERAL_TRANSFER_OUT = 7, // 担保品转出
    EMARGIN_BUY = 8, // 融资买入
    EREPAY_MARGIN_BY_SELL = 9, // 卖券还款
    ESHORT_SELL = 10, // 融券卖出
    EREPAY_STOCK_BY_BUY = 11, // 买券还券
    EREPAY_STOCK_DIRECT = 12, // 现券还券
};

enum EOrderOffset
{
    EOPEN = 1,
    ECLOSE = 2,
    ECLOSE_TODAY = 3,
    ECLOSE_YESTODAY = 4,
};

enum ERiskStatusType
{
    EPREPARE_CHECKED = 0, // 等待检查
    ECHECKED_PASS = 1, // 风控检查通过
    ECHECKED_NOPASS = 2, // 风控检查不通过
    ENOCHECKED = 3, // 不进行风控检查
    ECHECK_INIT = 4, // 初始化检查
};

enum EEngineType
{
    ETRADER_ORDER = 1,
};

enum StrategyEngine
{
    ELATENCYTEST = 0XFF00,
    EPORTFOLIO   = 0XFF01,
};

struct TOrderRequest
{
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    char Ticker[20];
    char ExchangeID[16];
    uint8_t BusinessType;
    uint8_t OrderType;
    uint8_t Direction;
    uint8_t Offset;
    uint8_t RiskStatus;
    int32_t OrderToken;
    int32_t EngineID;
    int32_t UserReserved1;
    int32_t UserReserved2;
    double Price;
    int32_t Volume;
    char RecvMarketTime[32];
    char SendTime[32];
    char RiskID[16];
    char Trader[16];
    int32_t ErrorID;
    char ErrorMsg[256];
    char UpdateTime[32];
};

struct TActionRequest
{
    char Colo[16];
    char Account[16];
    char OrderRef[32];
    char ExchangeID[16];
    uint8_t BusinessType;
    int32_t EngineID;
    uint8_t RiskStatus;
    char Trader[16];
    char RiskID[16];
    int32_t ErrorID;
    char ErrorMsg[256];
    char UpdateTime[32];
};

enum EOrderStatusType
{
    EORDER_SENDED = 1,
    EBROKER_ACK = 2,
    EEXCHANGE_ACK = 3,
    EPARTTRADED = 4,
    EALLTRADED = 5,
    ECANCELLING = 6,
    ECANCELLED = 7,
    EPARTTRADED_CANCELLED = 8,
    EBROKER_ERROR = 9,
    EEXCHANGE_ERROR = 10,
    EACTION_ERROR = 11,
    ERISK_ORDER_REJECTED = 12, // 风控拒绝报单申报
    ERISK_ACTION_REJECTED = 13, // 风控拒绝撤单申报
    ERISK_CHECK_INIT = 14, // 风控初始化
};


enum EOrderSide
{
    EOPEN_LONG = 1,
    ECLOSE_TD_LONG = 2,
    ECLOSE_YD_LONG = 3,
    EOPEN_SHORT = 4,
    ECLOSE_TD_SHORT = 5,
    ECLOSE_YD_SHORT = 6,
    ECLOSE_LONG = 7,
    ECLOSE_SHORT = 8,
    ESIDE_REVERSE_REPO = 9, // 国债逆回购申购
    ESIDE_SUBSCRIPTION = 10, // 新股、新债申购
    ESIDE_ALLOTMENT = 11, // 配股配债认购
    ESIDE_COLLATERAL_BUY = 12, // 担保品买入
    ESIDE_COLLATERAL_SELL = 13, // 担保品卖出
    ESIDE_MARGIN_BUY = 14, // 融资买入
    ESIDE_REPAY_MARGIN_BY_SELL = 15, // 卖券还款
    ESIDE_SHORT_SELL = 16, // 融券卖出
    ESIDE_REPAY_STOCK_BY_BUY = 17, // 买券还券
    ESIDE_REPAY_STOCK_DIRECT = 18, // 现券还券

};

struct TOrderStatus
{
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    char Ticker[20];
    char ExchangeID[16];
    uint8_t BusinessType;
    char OrderRef[32];
    char OrderSysID[32];
    char OrderLocalID[32];
    int32_t OrderToken;
    int32_t EngineID;
    int32_t UserReserved1;
    int32_t UserReserved2;
    uint8_t OrderType;
    uint8_t OrderSide;
    uint8_t OrderStatus;
    double SendPrice;
    uint32_t SendVolume;
    uint32_t TotalTradedVolume;
    double TradedAvgPrice;
    uint32_t TradedVolume;
    double TradedPrice;
    uint32_t CanceledVolume;
    double Commission;
    char RecvMarketTime[32];
    char SendTime[32];
    char InsertTime[32];
    char BrokerACKTime[32];
    char ExchangeACKTime[32];
    char RiskID[16];
    char Trader[16];
    int32_t ErrorID;
    char ErrorMsg[256];
    char UpdateTime[32];
};

struct TFastOrder
{
    char Account[16];
    char Ticker[32];
    char ExchangeID[16];
    uint64_t OrderRef;
    uint64_t OrderSysID;
    uint64_t OrderLocalID;
    uint64_t OrderToken;
    uint32_t EngineID;
    uint8_t OrderType;
    uint8_t Direction;
    uint8_t Offset;
    uint8_t OrderStatus;
    uint32_t RiskStatus;
    double SendPrice;
    uint32_t SendVolume;
    uint32_t TotalTradedVolume;
    uint32_t TradedVolume;
    double TradedAvgPrice;
    double TradedPrice;
    uint32_t CanceledVolume;
    uint64_t RecvMarketTime;
    uint64_t SendTime;
    uint64_t InsertTime;
    uint64_t BrokerACKTime;
    uint64_t ExchangeACKTime;
    uint64_t OrderTradedTime;
    uint64_t UpdateTime;
    uint32_t ErrorID;
    char ErrorMsg[128];
    char SOrderLocalID[32];
    char SOrderSysID[32];
    char RiskID[16];
};

struct TAccountFund
{
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    uint8_t BusinessType;
    double Deposit; // 入金
    double Withdraw; // 出金
    double CurrMargin; // 当前保证金
    double Commission; // 手续费
    double CloseProfit; // 平仓盈亏
    double PositionProfit; // 持仓盈亏
    double Available; // 可用资金
    double WithdrawQuota; // 可取资金额度
    double ExchangeMargin; // 交易所保证金
    double Balance; // 总资产
    double PreBalance; // 日初总资产
    char UpdateTime[32]; 
};

struct TFuturePosition
{
    int32_t LongTdVolume;
    int32_t LongYdVolume;
    int32_t LongOpenVolume;
    int32_t LongOpeningVolume;
    int32_t LongClosingTdVolume;
    int32_t LongClosingYdVolume;
    int32_t ShortTdVolume;
    int32_t ShortYdVolume;
    int32_t ShortOpenVolume;
    int32_t ShortOpeningVolume;
    int32_t ShortClosingTdVolume;
    int32_t ShortClosingYdVolume;
};

struct TStockPosition
{
    int32_t LongYdPosition; // 日初可用持仓
    int32_t LongPosition; // 当前总持仓
    int32_t LongTdBuy; // 今日买入量
    int32_t LongTdSell; // 今日卖出量
    int32_t MarginYdPosition; // 日初可用融资负债数量 
    int32_t MarginPosition; // 融资负债数量;
    int32_t MarginTdBuy; // 融资今日买入数量
    int32_t MarginTdSell; // 今日卖券还款数量
    int32_t ShortYdPosition; // 日初融券负债可用数量 
    int32_t ShortPosition; // 融券负债数量
    int32_t ShortTdSell; // 今日融券卖出数量
    int32_t ShortTdBuy; // 今日买券还券数量
    int32_t ShortDirectRepaid; // 直接还券数量
    int32_t SpecialPositionAvl; // 融券专项证券头寸可用数量
};

struct TAccountPosition
{
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    char Ticker[20];
    char ExchangeID[16];
    uint8_t BusinessType;
    union
    {
        TFuturePosition FuturePosition;
        TStockPosition StockPosition;
    };
    char UpdateTime[32];
};

enum ECommandType
{
    EUPDATE_RISK_LIMIT = 1,
    EDELETE_RISK_LIMIT = 2,
    EUPDATE_RISK_POSITION_LIMIT = 3,
    EDELETE_RISK_POSITION_LIMIT = 4,
    EUPDATE_RISK_ACCOUNT_LOCKED = 5,
    EDELETE_RISK_ACCOUNT_LOCKED = 6,
    EUPDATE_USERPERMISSION = 11,
    EKILL_APP = 21, 
    ESTART_APP = 22,
    ETRANSFER_FUND_IN = 31,
    ETRANSFER_FUND_OUT = 32,
    EREPAY_MARGIN_DIRECT = 33,
};

struct TCommand
{
    uint8_t CmdType;
    char Colo[16];
    char Account[16];
    char Command[512];
};

enum EEventLogLevel
{
    EINFO = 1,
    EWARNING = 2,
    EERROR = 3
};

struct TEventLog
{
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    char Ticker[20];
    char ExchangeID[16];
    char App[32];
    char Event[400];
    int32_t Level;
    char UpdateTime[32];
};

enum ERiskRejectedType
{
    EFLOW_LIMITED = 1,  // 流速限制
    ESELF_MATCHED = 2,  // 防自成交
    ETICKER_ACTION_LIMITED = 3, // Ticker撤单限制
    EORDER_ACTION_LIMITED = 4,  // 订单撤单限制
    EINVALID_PRICE = 5, // 价格无效
    EACCOUNT_NOT_FOUND = 6,  // 账户无效
    ETICKER_NOT_FOUND = 7,  // 合约无效
    EVOLUME_EXCEEDED = 8,   // 订单委托数量超限
    EREQUEST_LIMITED = 9,   // 订单申报次数限制
    EACCOUNT_LOCKED_ALL = 20,   // 禁止账户交易
    EACCOUNT_LOCKED_BUY = 21,   // 禁止账户买入
    EACCOUNT_LOCKED_BUY_OPEN = 22,   // 禁止账户买入开仓
    EACCOUNT_LOCKED_BUY_CLOSE = 23,   // 禁止账户买入平仓
    EACCOUNT_LOCKED_BUY_CLOSE_TODAY = 24,   // 禁止账户买入平今
    EACCOUNT_LOCKED_BUY_CLOSE_YESTODAY = 25,   // 禁止账户买入平今
    EACCOUNT_LOCKED_SELL = 26,   // 禁止账户卖出
    EACCOUNT_LOCKED_SELL_OPEN = 27,   // 禁止账户卖出开仓
    EACCOUNT_LOCKED_SELL_CLOSE = 28,   // 禁止账户卖出平仓
    EACCOUNT_LOCKED_SELL_CLOSE_TODAY = 29,   // 禁止账户卖出平今
    EACCOUNT_LOCKED_SELL_CLOSE_YESTODAY = 30,   // 禁止账户卖出平今
    EACCOUNT_LOCKED_OPEN = 31,   // 禁止账户开仓
    EACCOUNT_LOCKED_CLOSE = 32,   // 禁止账户开仓
    ETICKER_LOCKED_ALL = 40,   // 禁止合约交易
    ETICKER_LOCKED_BUY = 41,   // 禁止合约买入
    ETICKER_LOCKED_BUY_OPEN = 42,   // 禁止合约买入开仓
    ETICKER_LOCKED_BUY_CLOSE = 43,   // 禁止合约买入平仓
    ETICKER_LOCKED_BUY_CLOSE_TODAY = 44,   // 禁止合约买入平今
    ETICKER_LOCKED_BUY_CLOSE_YESTODAY = 45,   // 禁止合约买入平今
    ETICKER_LOCKED_SELL = 46,   // 禁止合约卖出
    ETICKER_LOCKED_SELL_OPEN = 47,   // 禁止合约卖出开仓
    ETICKER_LOCKED_SELL_CLOSE = 48,   // 禁止合约卖出平仓
    ETICKER_LOCKED_SELL_CLOSE_TODAY = 49,   // 禁止合约卖出平今
    ETICKER_LOCKED_SELL_CLOSE_YESTODAY = 50,   // 禁止合约卖出平今
    ETICKER_LOCKED_OPEN = 51,   // 禁止合约开仓
    ETICKER_LOCKED_CLOSE = 52,   // 禁止合约平仓
    ETICKER_LONG_LIMIT = 60,    // 账户多头持仓限制
    ETICKER_SHORT_LIMIT = 61,    // 账户空头持仓限制
    ETICKER_NET_LONG_LIMIT = 62,    // 账户净多头持仓限制
    ETICKER_NET_SHORT_LIMIT = 63,    // 账户净空头持仓限制
    ETICKER_LONG_INSUFFICIENT = 64,   // 账户多头持仓不足
    ETICKER_SHORT_INSUFFICIENT = 65,   // 账户空头持仓不足
    ESTRATEGY_LONG_LIMIT = 70,    // 策略多头持仓限制
    ESTRATEGY_SHORT_LIMIT = 71,    // 策略空头持仓限制
    ESTRATEGY_NET_LONG_LIMIT = 72,    // 策略净多头持仓限制
    ESTRATEGY_NET_SHORT_LIMIT = 73,    // 策略净空头持仓限制
};

enum ERiskReportType
{
    ERISK_LIMIT = 1,
    ERISK_POSITION_LIMIT = 2,
    ERISK_ACCOUNT_LOCKED = 3,
    ERISK_EVENTLOG = 4,
};

enum EAccountLockSide
{
    EUNLOCK = 0,
    ELOCK_ACCOUNT = 1,
    ELOCK_OPEN = 2,
    ELOCK_CLOSE = 3,
    ELOCK_BUY = 11,
    ELOCK_BUY_OPEN = 12,
    ELOCK_BUY_CLOSE = 13,
    ELOCK_BUY_CLOSE_TODAY = 14,
    ELOCK_BUY_CLOSE_YESTODAY = 15,
    ELOCK_SELL = 21,
    ELOCK_SELL_OPEN = 22,
    ELOCK_SELL_CLOSE = 23,
    ELOCK_SELL_CLOSE_TODAY = 24,
    ELOCK_SELL_CLOSE_YESTODAY = 25,
};

struct TRiskReport
{
    // common
    uint8_t ReportType;
    uint8_t BusinessType;
    char Colo[16];
    char Broker[16];
    char Product[16];
    char Account[16];
    char Ticker[20];
    char ExchangeID[16];
    char RiskID[16];
    char Trader[32];
    //  RiskLimitTable
    int32_t FlowLimit;
    int32_t CancelCount;
    int32_t CancelLimit;
    int32_t OrderCount;
    int32_t OrderLimit;
    int32_t OrderCancelLimit;
    // PositionLimitTable
    int32_t EngineID;
    int32_t LongVolume;
    int32_t ShortVolume;
    int32_t LongLimit;
    int32_t ShortLimit;
    int32_t ExposureLowerLimit;
    int32_t ExposureUpperLimit;
    // AccountLockedTable
    int32_t LockSide;
    // common
    char Event[400];
    char UpdateTime[32];
    int32_t ErrorID;
};

struct TLoadAverage
{
    double Min1;
    double Min5;
    double Min15;
    int32_t CPUS;
};

struct TCPUUsage
{
    double UserRate; // %user
    double SysRate; // %system
    double IdleRate; // %idle
    double IOWaitRate; // %iowait
    double IrqRate; // %irq
    double SoftIrqRate; // %softirq
    double UsedRate;// %CPU
};

struct TMemoryInfo
{
    double Total;
    double Free;
    double UsedRate;
};

struct TDiskInfo
{
    double Total;
    double Free;
    double UsedRate;
    double Mount1UsedRate;// 根目录挂载点使用率
    double Mount2UsedRate;// Home挂载点使用率
};

struct TColoStatus
{
    char Colo[16];
    char OSVersion[32];// 操作系统版本
    char KernelVersion[32];// 内核版本
    TLoadAverage LoadAverage;
    TCPUUsage CPUUsage;
    TMemoryInfo MemoryInfo;
    TDiskInfo DiskInfo;
    char UpdateTime[32];
};

struct TAppStatus
{
    char Colo[16];
    char Account[16];
    char AppName[32];
    int32_t PID;
    char Status[16];
    double UsedCPURate;
    double UsedMemSize;
    char StartTime[32];
    char LastStartTime[32];
    char CommitID[16];
    char UtilsCommitID[16];
    char APIVersion[32];
    char StartScript[400];
    char UpdateTime[32];
};

enum EMessageType
{
    ETest = 0XFF00,
    ELoginRequest = 0XFF01,
    ELoginResponse = 0XFF02,
    ECommand = 0XFF03,
    EEventLog = 0XFF04,
    EOrderStatus = 0XFF05,
    EAccountFund = 0XFF06,
    EAccountPosition = 0XFF07,
    EOrderRequest = 0XFF08,
    EActionRequest = 0XFF09,
    ERiskReport = 0XFF0A,
    EColoStatus = 0XFF0B,
    EAppStatus = 0XFF0C,
    EFastOrder = 0XFF0D,
    EFutureMarketData = 0XFF11,
    EStockMarketData = 0XFF12,
    ESpotMarketData = 0XFF13,
    ESSEIndex = 0XFF21,
    ESSETickOrder = 0XFF22,
    ESSETickTrade = 0XFF23,
    ESSESnapShot = 0XFF24,
    ESZEIndex = 0XFF31,
    ESZETickOrder = 0XFF32,
    ESZETickTrade = 0XFF33,
    ESZESnapShot = 0XFF34,
};

struct PackMessage
{
    uint32_t MessageType;
    union
    {
        TTest Test;                                     // 0XFF00
        TLoginRequest LoginRequest;                     // 0XFF01
        TLoginResponse LoginResponse;                   // 0XFF02
        TCommand Command;                               // 0XFF03
        TEventLog EventLog;                             // 0XFF04
        TOrderStatus OrderStatus;                       // 0XFF05
        TAccountFund AccountFund;                       // 0XFF06
        TAccountPosition AccountPosition;               // 0XFF07
        TOrderRequest OrderRequest;                     // 0XFF08
        TActionRequest ActionRequest;                   // 0XFF09
        TRiskReport RiskReport;                         // 0XFF0A
        TColoStatus ColoStatus;                         // 0XFF0B
        TAppStatus AppStatus;                           // 0XFF0C
        TFastOrder FastOrder;                           // 0XFF0D
        TFutureMarketData FutureMarketData;             // 0XFF11
        TStockMarketData StockMarketData;               // 0XFF12
        TSpotMarketData SpotMarketData;                 // 0XFF13
        TSSEIndex SSEIndex;                             // 0XFF21
        TSSETickOrder SSETickOrder;                     // 0XFF22
        TSSETickTrade SSETickTrade;                     // 0XFF23
        TSSESnapShot SSESnapShot;                       // 0XFF24
        TSZEIndex SZEIndex;                             // 0XFF31
        TSZETickOrder SZETickOrder;                     // 0XFF32
        TSZETickTrade SZETickTrade;                     // 0XFF33
        TSZESnapShot SZESnapShot;                       // 0XFF34
    };
    int32_t ChannelID;
    int64_t TimeStamp;
};

}

#endif // PACKMESSAGE_HPP
