#ifndef USRAI_H
#define USRAI_H

#include "ai.h"
#include <unordered_map>

extern tagGame tagUsrGame;
extern ins UsrIns;
/*##########DO NOT MODIFY THE CODE ABOVE##########*/

#include <set>
#include <map>

/* =====================================================================
 * 跨帧状态:宏与结构体定义
 * 这些状态跟着每局 UsrAI 实例存在,放在类尾的私有成员里。
 * ===================================================================== */

/* ---------- 建造链工人阶段 ---------- */
//0未开始 1市场 2兵营 3靶场 4补2房 5金矿旁仓库 6马厩 7补靶场 8补房屋 9完成
#define BUILDER_NONE        0
#define BUILDER_MARKET      1
#define BUILDER_CAMP        2   //兵营靶场提前,凑升级前置
#define BUILDER_RANGE       3
#define BUILDER_HOUSE_EARLY 4   //靶场后先补2间房缓解人口
#define BUILDER_GOLDSTOCK   5
#define BUILDER_STABLE      6   //铜器后军事链
#define BUILDER_COLLAGE     7
#define BUILDER_HOUSE       8   //链条末段补房屋
#define BUILDER_DONE        9

/* ---------- 猎鹿状态机阶段 ---------- */
#define HUNT_NONE   0
#define HUNT_GOTO   1   //赶路到鹿群
#define HUNT_KILL   2   //逐只猎杀
#define HUNT_BUILD  3   //建仓库
#define HUNT_GATHER 4   //采尸体
#define HUNT_DONE   5   //全部结束

//祭司探路状态
struct PriestExploreState {
    bool sorted;                  //是否已排序并算好3个目标
    int visitIndex;               //当前站0~2,3表示走完
    int tx[3], ty[3];             //3个目标块坐标
    int stillFrames;              //连续静止帧数,按局内帧去重,用来判到达
    double lastDR, lastUR;        //上帧细节坐标,判静止
    int lastSampleFrame;          //上次静止采样所在的局内帧,-1表示本局尚未采样
    PriestExploreState() { reset(); }
    void reset() {
        sorted = false;
        visitIndex = 0;
        stillFrames = 0;
        lastDR = lastUR = -1.0;
        lastSampleFrame = -1;
    }
};

//移动指令重发用的"上次目标/上次位置"记录
//用途:内核寻路失败时会把 DR0/UR0 改写成单位当前位置,之后不再重算路径,
//单位会永久停在原地而 AI 看不出异常;这里靠"目标没变且本体没动"识别这种空转。
struct MoveRelexState {
    double lastReqDR, lastReqUR;    //调用方"请求"的目标细节坐标(未经自愈偏移),用于判定目标是否真的变了
    double lastDR, lastUR;          //上一次实际"下发"的目标细节坐标(可能带自愈偏移)
    double DR, UR;                  //下发当时本体的细节坐标
    int    blockX, blockY;          //下发当时本体的块坐标
    bool   valid;                   //本记录是否有效
    int    stuck;                   //连续"同目标且没动"的次数,累加;到阈值后不再纠缠该目标
    MoveRelexState() { reset(); }
    void reset() {
        lastReqDR = lastReqUR = -1.0;
        lastDR = lastUR = DR = UR = -1.0;
        blockX = blockY = -1;
        valid = false;
        stuck = 0;
    }
};

//猎鹿状态机
struct HuntState {
    int phase;
    int hunter3SN, hunter4SN;          //第3、4个新村民
    std::set<int> carcassGatherers;    //第5~8个新村民,仓库建成后采尸
    int herdAnchorX, herdAnchorY;      //离市镇中心最近活体鹿,作锚点
    std::set<int> herdSN;              //鹿会逃跑,见过即永久登记
    int currentDeerSN;                 //当前集火目标
    bool stockBuildOrdered;            //仓库建造指令已下
    bool stockAssistOrdered;           //#4协助修建指令已下
    int stockBuildX, stockBuildY;      //仓库选址
    int stockOrderFrame;               //下单帧号,超时无地基重试
    HuntState() { reset(); }
    void reset() {
        phase = HUNT_NONE;
        hunter3SN = hunter4SN = -1;
        carcassGatherers.clear();
        herdAnchorX = herdAnchorY = -1;
        herdSN.clear();
        currentDeerSN = -1;
        stockBuildOrdered = false;
        stockAssistOrdered = false;
        stockBuildX = stockBuildY = -1;
        stockOrderFrame = -1;
    }
};

//农田建造/耕种状态
struct FarmState {
    int granaryX, granaryY;                 //开局谷仓坐标
    std::map<int,int> buildSites;           //key=位置编码 bx*100+by, value=建田村民SN
    std::map<int,int> ownSN;                //村民SN -> 自己建成的农田SN
    int lastConvertFrame;                   //最近一次农田转换下单帧
    FarmState() { reset(); }
    void reset() {
        granaryX = granaryY = -1;
        buildSites.clear(); ownSN.clear();
        lastConvertFrame = -999;
    }
};

//建造链工人状态
struct BuilderChainState {
    int villagerSN;
    int phase;
    int buildX, buildY;             //本步建筑选址
    int orderFrame;                 //本步下单帧,超时无地基换址
    int marketX, marketY;           //市场坐标,早期选址基准
    int houseEarlyBase;             //进入早期补房阶段时的房屋基数
    BuilderChainState() { reset(); }
    void reset() {
        villagerSN = -1;
        phase = BUILDER_NONE;
        buildX = buildY = -1;
        orderFrame = -1;
        marketX = marketY = -1;
        houseEarlyBase = -1;
    }
};

//开局选址基准点
struct BuildBase {
    bool set;
    int homeX, homeY;       //开局房屋,民用建筑基准
    int towerX, towerY;     //开局箭塔,军事建筑基准
    BuildBase() { reset(); }
    void reset() {
        set = false;
        homeX = homeY = towerX = towerY = -1;
    }
};

//开局分工/新村民登记/金矿工人
struct EarlyEconState {
    bool initDone;                      //开局8人已首次分工
    std::set<int> initialSN;            //开局8人SN集合
    int firstBuilderSN;                 //第一任建造工,离资源最远的1人
    bool firstBuilderRetired;           //第一任已退役转伐木
    int newBornCount;                   //已登记新村民数量
    std::map<int,int> newIndex;         //新村民SN -> 出生序号
    std::set<int> goldMiners;           //已派挖金村民
    EarlyEconState() { reset(); }
    void reset() {
        initDone = false;
        initialSN.clear();
        firstBuilderSN = -1;
        firstBuilderRetired = false;
        newBornCount = 0;
        newIndex.clear();
        goldMiners.clear();
    }
};

class UsrAI:public AI
{
public:
    UsrAI(){this->id=0;}
    ~UsrAI(){}

private:
    void processData() override;
    int AddToIns(instruction ins) override
        {
            UsrIns.lock.lock();
            ins.id=UsrIns.g_id;
            UsrIns.g_id++;
            UsrIns.instructions.push(ins);
            UsrIns.lock.unlock();
            return ins.id;
        }
    tagInfo getInfo(){return tagUsrGame.getInfo();}
    void clearInsRet() override
    {
        tagUsrGame.clearInsRet();
    }
    /*##########DO NOT MODIFY THE CODE IN THE CLASS##########*/




/*##########YOUR CODE BEGINS HERE##########*/
    // ================== 通用工具:坐标换算与指令节流 ==================
    //返回一格的长度
    double blockLength();
    //块坐标转细节坐标,取格中心
    double detailOf(int block);
    //计算两个块坐标之间的距离
    double distanceBlock(int x1, int y1, int x2, int y2);
    //单位能否下指令,防每帧重复
    bool canOrder(int sn, int gap);
    //记录单位下令时间
    void rememberOrder(int sn);
    //带"卡住自愈"的移动下单:单位真在走就原样下发,目标没变且本体没动时把落点偏开半格
    bool moveOrder(const tagInfo& info, int sn, double dr, double ur);

    // ================== 实体查询 ==================
    //数某建筑数量,含未建成
    int countBuilding(const tagInfo& info, int buildType);
    //找首个已建成某建筑SN,找不到-1
    int findBuilding(const tagInfo& info, int buildType);
    //按类型和块坐标找建筑,地基建成均可,找不到NULL
    const tagBuilding* findBuildingAt(const tagInfo& info, int buildType, int bx, int by);
    //建筑是否在忙,Project不为0
    bool isBuildingBusy(const tagInfo& info, int sn);
    //某种士兵的数量
    int countArmy(const tagInfo& info, int armyType);
    //某村民是否存在且空闲
    bool isVillagerIdle(const tagInfo& info, int sn);

    // ================== 敌人查询 ==================
    //全图最近敌人(以细节坐标计算),返回SN和位置;只取敌军
    int findNearestEnemy(const tagInfo& info, double fromDR, double fromUR, double maxRange,
                         int& outX, int& outY, double& outDR, double& outUR);

    // ================== 建筑选址 ==================
    //该位置能否放下size乘size建筑
    bool canBuildHere(const tagInfo& info, int x, int y, int size);
    //rMin 到 rMax 环上找空地,outer=false 由内向外,true 由外向内
    bool findBuildPlaceRange(const tagInfo& info, int& x, int& y, int size,
                             int centerX, int centerY, int rMin, int rMax, bool outer = false);
    //以中心点向外逐圈找建筑空地
    bool findBuildPlace(const tagInfo& info, int& x, int& y, int size, int centerX, int centerY, bool outer = false);
    //都以开局房屋为基准,无则用市镇中心
    void getBuildBase(int category, int& bx, int& by);
    //建造下单收尾:HumanBuild、rememberOrder,工种置WORK_BUILD
    void orderBuild(const tagInfo& info, int sn, int buildingType, int bx, int by);

    // ================== 经济:分工、采集、农田与建造 ==================
    /* ---------- 前期经济总入口 ---------- */
    //前期经济入口,开局分工、新村民派活、采集维护、金矿、猎鹿
    void earlyEcon(const tagInfo& info);
    /* ---------- 开局分工与村民登记 ---------- */
    //开局8人就近分工,4浆果3伐木1建房
    void initialAssign(const tagInfo& info);
    //登记新村民,按出生序号派活
    void registerNewVillagers(const tagInfo& info);
    /* ---------- 村民生产与时代升级 ---------- */
    //让市镇中心生产村民
    void makeVillager(const tagInfo& info);
    //市镇中心从工具时代升到铜器时代
    void upgradeAge(const tagInfo& info);
    /* ---------- 资源分配 ---------- */
    //按资源找最近存放点,浆果鹿走谷仓树金走仓库,无则市镇中心
    bool findDepositForResource(const tagInfo& info, int resType, int rx, int ry,
                                int& outDX, int& outDY);
    //分散择优:同工种按在采人数升序、评分次之挑资源,cap>0跳过满员,无则-1
    //deadOnly 时只收尸体,considerDeposit 时评分叠加资源到存放点距离
    //另跳过四正邻被资源/建筑全占的目标,见 resReachable
    int pickResource(const tagInfo& info, int vbx, int vby, int resType, int workType,
                     bool deadOnly, bool considerDeposit, int cap, std::set<int>* skip);
    //就近派同类资源,允许多人同一资源,返回资源 SN,无则 -1
    //considerDeposit 时综合村民到资源与资源到存放点的距离
    //maxLoad>0 时启用防拥挤,该资源采集人数达上限则跳过,优先 0 人其次 1 人
    //skipThisFrame 非空时跳过本帧已分配的资源,防同帧重复派工
    int assignNearestResource(const tagInfo& info, int villagerSN, int resType, int workType,
                              bool requireDead = false, bool considerDeposit = false,
                              int maxLoad = 0, std::set<int>* skipThisFrame = NULL);
    /* ---------- 采集维护 ---------- */
    //鹿尸体重派,选采集人数最少且最近的尸体
    void reassignCarcass(const tagInfo& info, const tagFarmer& f, std::set<int>& skipThisFrame);
    //浆果村民维护,市场建成转农田,否则续采,无浆果转砍树
    void maintainBerryVillager(const tagInfo& info, const tagFarmer& f, std::set<int>& skipThisFrame);
    //采集维护,采集工种村民空闲即重派
    void maintainGather(const tagInfo& info);
    /* ---------- 猎鹿状态机 ---------- */
    //GOTO阶段,#3赶往锚点#4跟随,两人就位转KILL
    void huntGotoStep(const tagInfo& info, int h3bx, int h3by, double h3dr, double h3ur);
    //KILL阶段,选活体两人集火,目标失效才重选,射程内优先,全灭转BUILD
    void huntKillStep(const tagInfo& info, int h3bx, int h3by,
                      double h3dr, double h3ur);
    //BUILD阶段,#3在锚点旁建仓库,建成转GATHER,下单100帧无地基重试并复位
    void huntBuildStockStep(const tagInfo& info);
    //GATHER阶段,统计剩余尸体,全部采完转DONE,派活交给maintainGather
    void huntGatherStep(const tagInfo& info);
    //猎鹿状态机
    void deerHuntSM(const tagInfo& info);
    /* ---------- 农田 ---------- */
    //就近建农田,谷仓四周优先,建成后固定耕种
    bool startFarmForVillager(const tagInfo& info, int villagerSN);
    //在建农田维护,建成即耕种自己的田,下单150帧无地基退回浆果
    void maintainFarmBuild(const tagInfo& info);
    //固定耕种维护,空闲时对自己的农田重新下令
    void maintainFarmWork(const tagInfo& info);
    /* ---------- 房屋建造 ---------- */
    //第一任建造工阶段1,盖4间房屋保人口
    void buildHouse(const tagInfo& info);
    //下单升铜器后抽调2名伐木工专职建房到12间,满后转正常;房屋补满前暂停农田
    void maintainHouseBuilders(const tagInfo& info);
    /* ---------- 金矿工人 ---------- */
    //金矿仓库建成后派3名村民挖金
    void assignGoldMiners(const tagInfo& info);

    // ================== 建造链:第二任建造工 ==================
    //#9村民建造链状态机
    void builderChain(const tagInfo& info);

    // ================== 科技研究 ==================
    //研究各种科技
    void researchTech(const tagInfo& info);

    // ================== 调试输出 ==================
    //科技研究总览,每60秒
    void reportTechStatus(const tagInfo& info);
    //村民工作状态,每15秒
    void reportVillagers(const tagInfo& info);
    //当前资源数量,每15秒
    void reportResource(const tagInfo& info);
    //祭司位置与士兵数量,每30秒
    void reportUnits(const tagInfo& info);

    // ================== 造兵 ==================
    //按单条配方生产,成功true
    bool tryProduce(const tagInfo& info, const struct ArmyRecipe& r);
    //按兵种配方表生产士兵
    void makeArmy(const tagInfo& info);

    // ================== 军事:跟随、箭塔与阶段3反攻 ==================
    /* ---------- 通用:跟随祭司与迎敌 ---------- */
    void armyFight(const tagInfo& info);
    /* ---------- 阶段2:兵力在祭司周围集结 ---------- */
    void stage2RallyByPriest(const tagInfo& info, int priestX, int priestY);
    /* ---------- 箭塔防守 ---------- */
    //单座箭塔按游标轮换射程内候选目标,距离用曼哈顿口径,返回目标 SN
    int findTowerTarget(const tagInfo& info, double towerDR, double towerUR, double rangeLimit);
    //箭塔自动攻击射程内的敌人
    void towerFight(const tagInfo& info);
    /* ---------- 阶段3工具 ---------- */
    //发 INS_CANCEL 取消当前动作,唯一能让单位停下的一步
    void cancelAction(int sn);
    //离市镇中心最远的角点,夹到 1~98,阶段3骑兵首个目的地
    void farCorner(int& outX, int& outY);
    //阶段3补建缺失的关键建筑
    void ensureKeyBuildings(const tagInfo& info);
    /* ---------- 阶段3总控 ---------- */
    //阶段3总控:人口闸门一开就打(祭司周边集结在RELFRAME后停用);集结网格沿用slotPoint
    void armyCounterAttack(const tagInfo& info);
    /* ---------- 阶段3集结网格 ---------- */
    //第idx个落点的块坐标:以锚点为中心的方形环由内向外取,相邻落点间隔STAGE3_SLOT_GAP格;
    //间隔2格避开内核"目标格四正邻全被占则判不可达"的特性
    void slotPoint(int ax, int ay, int idx, int& outX, int& outY);
    //单侧屏护落点:阵型密度同slotPoint,只保留位于"祭司->最远角点"半平面内的格子;无格回退slotPoint
    void slotPointGuard(int ax, int ay, int idx, int& outX, int& outY,
                        int cornerX, int cornerY);
    /* ---------- 阶段3集结完毕后的战略 ---------- */
    //算目的地D:固定取最远角点附近首个可达地块,扫不到就用角点自身
    bool computeStage3DestD(const tagInfo& info, int& dx, int& dy);
    //该点周围range格内的敌军数量,只数敌军队
    int enemiesNear(const tagInfo& info, int bx, int by, double range);
    //推进:视野内无敌军时全体向最远角点走,每帧重令,卡住也能自己纠正
    void stage3March(const tagInfo& info);
    //交战分派:阶段3全体士兵集火距市镇中心最近的敌人,祭司另行指挥
    void stage3FightAll(const tagInfo& info);
    //集结完毕后的战略入口:推进与交战分派
    void stage3CombatOn(const tagInfo& info);
    //落点流控:攻塔链激活后全部村民向祭司转化落点集结,士兵打塔即触发祭司出发
    bool stage3RallyToSlot(const tagInfo& info);

    /* ---------- 阶段3:弓兵近敌后撤 ---------- */
    //该弓兵是否正在后撤途中,是则本帧不参战
    bool isS3Retreating(int sn);
    //弓兵后撤:被集火目标逼近5格内就朝市镇中心退3格,退完解除,下帧重新接敌
    void stage3Retreat(const tagInfo& info);

    // ================== 祭司 ==================
    /* ---------- 查询与安全点 ---------- */
    //找祭司编号和位置
    void findPriest(const tagInfo& info, int& sn, int& bx, int& by, double& dr, double& ur);
    //祭司安全点,有箭塔去箭塔旁,无则去市镇中心旁,找不到返回 false
    bool findPriestSafeSpot(const tagInfo& info, int& x, int& y);
    /* ---------- 开局探路 ---------- */
    //祭司开局探路,依次走最近边中点、第二近边中点、市镇中心
    void priestExplore(const tagInfo& info);
    /* ---------- 治疗与转化 ---------- */
    //安全点旁给2格内受伤己方单位治疗
    void priestHealNearby(const tagInfo& info, int priestSN, int px, int py);
    //在 range 格内选生命值最高的敌方单位作转化目标,同血量取近;返回 SN,无则 -1
    int findBestConvertTarget(const tagInfo& info, int priestX, int priestY,
                              double range, int& outX, int& outY,
                              double& outDR, double& outUR);
    /* ---------- 攻塔转化 ---------- */
    //我方士兵开始攻击敌方箭塔后,祭司前往武器工程厂四周最近可达点并转化;接管返回true
    bool priestAssaultTower(const tagInfo& info);
    /* ---------- 主行为 ---------- */
    void priestBehavior(const tagInfo& info);

    // ================== 框架:地图、阶段与主循环 ==================
    /* ---------- 地图维护 ---------- */
    //地图信息更新到gameMap数组
    void updateMapInfo(const tagInfo& info);
    /* ---------- 开局基准点 ---------- */
    //抓开局房屋箭塔作选址基准
    void captureBasePoints(const tagInfo& info);
    /* ---------- 阶段切换 ---------- */
    //按局内帧和文明阶段推进gameStage
    void updateStage(int relativeFrame, const tagInfo& info);
    /* ---------- 主循环 ---------- */
    //每帧主流程,processData调用
    void strategyMain(const tagInfo& info);

    // ==================================================================
    // 跨帧状态成员,随实例构造获得初值
    // ==================================================================
    /* ---------- 状态结构体 ---------- */
    PriestExploreState priestExp;
    HuntState huntSt;
    FarmState farmSt;
    BuilderChainState builder;
    BuildBase baseInfo;
    EarlyEconState econ;
    /* ---------- 阶段3调度 ---------- */
    bool s3ArmyReady = false;      //开打闸门:人口首次达上限-1即置真,锁存不解除
    bool s3MarchLogged = false;    //探针:首次发出推进令只打一条日志
    /* ---------- 诊断探针的节流帧(纯输出用,不参与任何决策) ---------- */
    int ageProbeFrame = -1;        //升级门槛探针
    int foodProbeFrame = -1;       //浆果/建田探针
    int farmProbeFrame = -1;       //建田找地探针
    int foodFailFrame = -1;        //食物链断掉探针
    int carcassProbeFrame = -1;    //鹿尸耗尽探针
    int huntProbeFrame = -1;       //猎鹿状态机探针
    int armyProbeFrame = -1;       //造兵门槛探针
    int buildProbeFrame = -1;      //建造链探针
    int goldProbeFrame = -1;       //金矿仓库选址探针
    int priestProbeFrame = -1;     //祭司后撤探针
    int priestExpProbeFrame = -1;  //祭司探路状态探针
    int  s3DestX = -1, s3DestY = -1;             //目的地D块坐标
    std::map<int,int> s3AtkTarget; //单位SN -> 当前攻击目标SN
    bool s3PriestTowerOn = false;  //祭司攻塔链已激活
    int  s3SlotX = -1, s3SlotY = -1;   //祭司转化落点块坐标
    bool s3SlotLocked = false;     //落点已算定,不再重算
    bool s3RallyToSlot = false;    //落点流控已激活
    /* ---------- 阶段3:弓兵近敌后撤(朝市镇中心退3格,退完重新接敌) ---------- */
    std::set<int> s3Retreating;    //正在后撤途中的弓兵SN,在途期间不参与交战
    /* ---------- 阶段2集结 ---------- */
    std::set<int> s2ArcSettled;              //到过网格位即永久自由
    std::map<int,int> s2ArcJoinFrame;        //未归队单位 -> 首次要求归位帧
    /* ---------- 核心状态 ---------- */
    int gameStage = 1;             //当前阶段1~3
    int townX = -1, townY = -1;    //市镇中心块坐标
    std::map<int,int> villagerWork;   //村民SN -> 工种
    std::map<int,int> lastOrderFrame; //单位SN -> 上次下令帧
    std::map<int,MoveRelexState> moveRelex; //单位SN -> 移动重发去抖状态
    int towerCursor = 0;           //箭塔选目标游标
    /* ---------- 科技标记 ---------- */
    bool hasWoodTech = false;       //市场伐木
    bool hasGoldTech = false;       //市场金矿
    bool hasFarmTech = false;       //市场驯养动物
    bool hasPlowTech = false;       //市场犁
    bool hasArcherDefTech = false;  //仓库弓兵防御
    bool hasArcherScaleTech = false;//仓库弓兵鳞甲
    bool hasCraftTech = false;      //市场工艺
    bool hasCompositeTech = false;  //靶场复合弓
    bool hasLogistics = false;      //兵营后勤学
    bool hasWheelTech = false;      //市场车轮
    bool hasAgeUp = false;          //内核已接受升级时代指令
    int agePendingId = -1;          //升级时代指令 id,-1 表示当前无待确认单
    int agePendingFrame = -1;       //升级时代下单帧,供超时重发
    int ageYieldUntil = -1;         //升级缺粮时让出产人的截止局内帧,-1 表示不让路
    int techPendingIdx = -1;        //待确认科技下标,-1 表示当前无待确认单
    int techPendingSN = -1;         //待确认科技下单建筑SN
    int techPendingFrame = -1;      //待确认下单帧
    int techPendingInsId = -1;      //待确认下单的指令 id,用于查 ins_ret 回执
    /* 每条科技各自一份在研状态。
     * techRunning/techRunningIdx 做成全局单例时,只要有一条科技挂在在研中,
     * 别的建筑上的科技即使内核已开工也永远置不上标志,OJ 端点复合弓就这么卡的。 */
    bool techResolved[10]{};        //本条已被内核受理,回执成功或 Project 对上
    bool techInProgress[10]{};      //本条正在研,等动作结束才算研成
    int  techRunningIdx[10]{};      //本条在研时所属建筑的 SN,PROJECT 判据用
    int techReportFrame = -1;       //科技总览上次输出帧
    int villagerReportFrame = -1;   //村民状态上次输出帧
    int resReportFrame = -1;        //资源数量上次输出帧
    int unitReportFrame = -1;       //祭司位置与士兵数量上次输出帧
    /* ---------- 帧与地图 ---------- */
    int gameStartFrame = -1;       //本局首帧绝对帧
    int g_relFrame = 0;            //局内帧
    int gameMap[100][100]{};       //0草地 1海洋 -1未探索
    bool mapRefreshed = false;     //地图首帧全量已刷,此后走增量
    /* ---------- 专职建房与可变上限 ---------- */
    int houseBuilderSN[2] = {-1, -1};  //两名专职建房村民SN
    bool houseBuildersDone = false;    //2人建房任务已完成
    int farmLimit = 3;             //农田上限,下单升级后置10
    int goldCap = 3;               //挖金人数,下单升级后置4
};




/*##########YOUR CODE ENDS HERE##########*/
#endif // USRAI_H
