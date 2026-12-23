#include "UsrAI.h"
#include <cmath>
#include <cstdlib>
#include <climits>
#include <algorithm>
#include <vector>
#include <map>
#include <set>
using namespace std;

tagGame tagUsrGame;
ins UsrIns;
/*##########DO NOT MODIFY THE CODE ABOVE##########*/
// =====================================================================
// AI 策略代码
// villagerWork 记录村民工种,跨帧保持;每帧取游戏信息,按固定顺序安排经济、建造、科技、造兵、防守和祭司。
// 建造分两任:第一任开局8人中离资源最远者,盖4房后退役伐木;
// 第二任为建造链工人,串行建市场→兵营→靶场→补2房→金矿旁仓库→马厩→补靶场至3座→补房屋至12间。
// 阶段1:升级铜器之前,祭司探路与开局采集,不造兵
// 阶段2:防御第二、三波,研究科技并造兵
//阶段3:锚点集结后向敌方推进,士兵打箭塔,祭司转化武器工程厂
// =====================================================================
/* ---------- 工种编号 ---------- */
#define WORK_NONE      0   //没有工作
#define WORK_BERRY     1   //采浆果
#define WORK_WOOD      2   //砍树
#define WORK_GOLD      5   //挖金矿
#define WORK_FARM      6   //种田
#define WORK_BUILD     7   //专职建造
#define WORK_DEER      8   //采集鹿尸体
#define WORK_FARMBUILD 9   //浆果采完,谷仓旁建农田

/* ---------- 祭司时间常量 ---------- */
#define PRIEST_EXPLORE_END_FRAME 5600   //局内帧,第一波6000帧,留400帧回程
#define BERRY_GRANARY_RADIUS 5          //浆果5格内无已建成谷仓则不采
#define GOLD_STOCK_RADIUS 13            //金矿13格内无已建成仓库则不采
                                        //原值7过严:仓库BlockDR/UR与金矿资源坐标的口径不同,
                                        //实测金矿(78,63)/(78,65)到仓库(86,62)有8.06/8.54格,
                                        //被7格门限全部拒掉,挖金村民永久闲置;放宽到13容得下这类距离

// =====================================================================
// 策略常量:目标数量、时间轴与阶段3参数
// =====================================================================
/* ---------- 目标数量与权重 ---------- */
static const int TARGET_VILLAGER_TOTAL = 20;   //开局8人加新生12人,共20
static const int WANT_HOUSE_EARLY  = 4;        //工具时代房屋目标
static const int WANT_HOUSE_BRONZE = 12;       //下单升级后房屋目标12
static const double DEPOSIT_WEIGHT = 1.0;      //资源到存放点距离的评分权重
/* ---------- 阶段时间轴与兵力目标 ---------- */
static const int ARMY_W2_FRAME     = 13500;    //第二波,局内帧
static const int ARMY_W3_FRAME     = 21000;    //第三波,局内帧
static const int STAGE3_FRAME      = 24000;    //进入反攻阶段,局内帧
static const int WANT_ARMY_W1      = 6;        //第一波前兵力
static const int WANT_ARMY_W2      = 18;       //第二波前兵力
static const int WANT_ARMY_W3      = 22;       //第三波前兵力
static const int SLINGER_FIRST_NUM = 5;        //铜器先出5个投石兵,再转复合弓兵分支
static const int TOWER_ROTATE_FRAME = 35;      //箭塔攻击间隔1.4秒,轮换候选目标
static const int TECH_CONFIRM_TIMEOUT = 30;   //科技下单后等待内核开工的帧数,超过即判为被拒单
static const int AGE_ORDER_RETRY_GAP = 30;     //升级时代被拒/丢失后重发的最小间隔帧数
static const int AGE_YIELD_FRAMES    = 30;     //升级因食物不足被拒后,让出产人的帧数
/* ---------- 调试输出节流 ---------- */
static const int TECH_REPORT_INTERVAL  = 1500;  //科技总览:60秒
static const int VILLAGER_REPORT_INTERVAL = 375; //村民工作状态:15秒
static const int RESOURCE_REPORT_INTERVAL = 375; //资源数量:15秒
static const int UNIT_REPORT_INTERVAL = 750;    //祭司位置与士兵数量:30秒
/* ---------- 阶段3调度参数 ---------- */
static const int STAGE3_ORDER_GAP   = 30;      //同一单位重令间隔帧数,被撞开或卡住后自动纠正
static const int STAGE3_ARRIVE_TOL  = 3;       //距目标<=该值视为已到位,不再重复下令
//落点网格参数,单位为格,乘blockLength()换算细节长度
//落点按锚点方形环由内向外铺开,环半径按STAGE3_SLOT_GAP递增;
//间隔2格保证任一落点四正邻不被其它落点占据,全被占时内核判终点封闭,单位原地不动
static const int STAGE3_SLOT_GAP      = 2;     //相邻落点间隔格数,也是方形环的半径步长
static const int STAGE3_SLOT_MAX_RING = 10;    //方形环最大环号,用尽后兜底返回锚点
static const int STAGE3_GUARD_SKIP_RING = 2;   //单侧屏护专用跳环数,从环3起铺
                                                //让村民屏障与祭司隔2环共4格,免得撞上
static const double STAGE3_REGROUP_TOL = 2.0;  //归队容差,单位为身位,运行时乘CRASHBOX_SINGLEOB换算
//交战规则
static const int STAGE3_FIGHT_GAP    = 20;     //同一单位重下攻击令的最小间隔帧数,0.8秒
//祭司周边集结的失效时间:局内帧到这个数之后就不再往祭司身上凑,改由阶段3推进逻辑接管。
//数值与进入阶段3的帧轴一致(24000帧=16分钟),所以"阶段3开头那段"仍按祭司集结。
static const int STAGE3_PRIEST_RALLY_END = 24000;
//阶段2兵力集结:复用阶段3网格,锚点换成祭司
static const double STAGE2_REGROUP_TOL = 2.0;  //距自己的网格位<=该值格即算归队
static const int STAGE2_REGROUP_TIMEOUT = 600; //归队超时帧数,24秒,被地形卡住也接纳
static const int STAGE2_ORDER_GAP      = 30;   //同一单位两次下达移动指令的最小间隔帧数,1.2秒
/* ---------- 诊断探针的节流间隔 ---------- */
//只影响日志输出频率,不影响任何决策。按需调大调小即可。
static const int AGE_PROBE_INTERVAL    = 750;   //升级门槛探针:30秒
static const int FOOD_PROBE_INTERVAL   = 750;   //食物经济探针:30秒
static const int ARMY_PROBE_INTERVAL   = 750;   //造兵门槛探针:30秒
static const int HUNT_PROBE_INTERVAL   = 1500;  //猎鹿状态机探针:60秒
/* ---------- 阶段3:弓兵近敌后撤 ---------- */
//被集火目标逼近到 S3_RETREAT_TRIGGER 格内就朝市镇中心退 S3_RETREAT_STEP 格,
//退完由 stage3Retreat 识别(本人转IDLE)并解除状态,下一帧重新接敌。
//后撤期间不参战:内核的纯移动关系没有开火阶段,不下攻击令就不会中途换掉移动关系。
static const int    S3_RETREAT_TRIGGER   = 5;     //触发距离,单位:格
static const int    S3_RETREAT_STEP      = 3;     //后撤格数,沿"自己->市镇中心"方向
static const int    S3_RETREAT_ORDER_GAP = 60;    //同一弓兵两次后撤的最小间隔帧数,2.4秒
static const double S3_RETREAT_NEAR_TOWN = 8.0;   //离市镇中心不足此格数则不再退,免得一路退回家
// =====================================================================
// 文件级静态工具函数
// =====================================================================
/* ---------- 几何与选址 ---------- */
//值夹取
static int clampBlock(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

//资源占地边长,石金森林2x2,浆果动物1x1
static int resourceBlockSize(int resType)
{
    if (resType == RESOURCE_STONE || resType == RESOURCE_GOLD
        || resType == RESOURCE_TREE) {
        return 2;
    }
    return 1;
}

//建筑占地边长,房屋箭塔2x2,其余3x3
static int buildingBlockSize(int buildType)
{
    if (buildType == BUILDING_HOME || buildType == BUILDING_ARROWTOWER) {
        return 2;
    }
    return 3;
}

//建造木材常量,箭塔用石头返回0
static int buildWoodCost(int buildType)
{
    switch (buildType) {
    case BUILDING_MARKET:    return BUILD_MARKET_WOOD;
    case BUILDING_ARMYCAMP:  return BUILD_ARMYCAMP_WOOD;
    case BUILDING_RANGE:     return BUILD_RANGE_WOOD;
    case BUILDING_STABLE:    return BUILD_STABLE_WOOD;
    case BUILDING_COLLAGE:   return BUILD_COLLAGE_WOOD;
    case BUILDING_HOME:      return BUILD_HOUSE_WOOD;
    case BUILDING_STOCK:     return BUILD_STOCK_WOOD;
    default:                 return 0;
    }
}

//候选框是否与某建筑重叠,建筑外扩1格通道
static bool overlapWithBuilding(int bX, int bY, int bSize, int x, int y, int size)
{
    int x1 = bX - 1, y1 = bY - 1;
    int x2 = bX + bSize + 1, y2 = bY + bSize + 1;
    return (x1 < x + size && x2 > x && y1 < y + size && y2 > y);
}
/* ---------- 资源查询 ---------- */
//资源列表按SN找,找不到NULL
static const tagResource* findResourceBySN(const tagInfo& info, int sn)
{
    for (unsigned int i = 0; i < info.resources.size(); i++) {
        if (info.resources[i].SN == sn) return &info.resources[i];
    }
    return NULL;
}

//块坐标到某类有余量资源的最近距离
static double nearestResourceDist(const tagInfo& info, int blockX, int blockY, int resType)
{
    double best = 99999999.0;
    for (unsigned int i = 0; i < info.resources.size(); i++) {
        const tagResource& r = info.resources[i];
        if (r.Type != resType || r.Cnt <= 0) continue;
        int dx = r.BlockDR - blockX;
        int dy = r.BlockUR - blockY;
        double d = sqrt((double)(dx * dx + dy * dy));
        if (d < best) best = d;
    }
    return best;
}

//该点周围radius格内是否有已建成的指定建筑
static bool buildingNearby(const tagInfo& info, int type, int bx, int by, double radius)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == type
            && info.buildings[i].Percent >= 100) {
            int gx = info.buildings[i].BlockDR;
            int gy = info.buildings[i].BlockUR;
            int dx = bx - gx;
            int dy = by - gy;
            double d = sqrt((double)(dx * dx + dy * dy));
            if (d <= radius) return true;
        }
    }
    return false;
}
//资源占地外圈四正邻是否有空位,全被占则视为被包围不可达
static bool resReachable(const tagInfo& info, const tagResource& r)
{
    int size = resourceBlockSize(r.Type);
    int x1 = r.BlockDR - 1, x2 = r.BlockDR + size;
    int y1 = r.BlockUR - 1, y2 = r.BlockUR + size;
    int xs[4] = { x1, x2, r.BlockDR, r.BlockDR };
    int ys[4] = { r.BlockUR, r.BlockUR, y1, y2 };
    for (int k = 0; k < 4; k++) {
        int x = xs[k], y = ys[k];
        if (x < 0 || y < 0 || x > 99 || y > 99) continue;
        bool occupied = false;
        //被其它资源占住
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            const tagResource& o = info.resources[i];
            if (o.SN == r.SN) continue;
            int os = resourceBlockSize(o.Type);
            if (x >= o.BlockDR && x < o.BlockDR + os
                && y >= o.BlockUR && y < o.BlockUR + os) { occupied = true; break; }
        }
        if (occupied) continue;
        //被建筑占住
        for (unsigned int i = 0; i < info.buildings.size(); i++) {
            const tagBuilding& b = info.buildings[i];
            int bs = buildingBlockSize(b.Type);
            if (x >= b.BlockDR && x < b.BlockDR + bs
                && y >= b.BlockUR && y < b.BlockUR + bs) { occupied = true; break; }
        }
        if (occupied) continue;
        for (unsigned int i = 0; i < info.enemy_buildings.size(); i++) {
            const tagBuilding& b = info.enemy_buildings[i];
            int bs = buildingBlockSize(b.Type);
            if (x >= b.BlockDR && x < b.BlockDR + bs
                && y >= b.BlockUR && y < b.BlockUR + bs) { occupied = true; break; }
        }
        if (occupied) continue;
        return true;   //找到一格空位即视为可达
    }
    return false;
}

/* ---------- 单位查询 ---------- */
//按SN找村民只读指针
static const tagFarmer* getVillager(const tagInfo& info, int sn)
{
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        if (info.farmers[i].SN == sn) return &info.farmers[i];
    }
    return NULL;
}

//取村民块坐标
static bool farmerBlock(const tagInfo& info, int sn, int& bx, int& by)
{
    const tagFarmer* f = getVillager(info, sn);
    bx = f->BlockDR;
    by = f->BlockUR;
    return true;
}

//取村民块坐标与细节坐标
static bool farmerDetail(const tagInfo& info, int sn, int& bx, int& by, double& dr, double& ur)
{
    const tagFarmer* f = getVillager(info, sn);
    bx = f->BlockDR;
    by = f->BlockUR;
    dr = f->DR;
    ur = f->UR;
    return true;
}
//威胁兵种类别:0=弓兵这类远战单位 1=近战兵 -1=不算威胁如投石车
static int threatCategory(int sort)
{
    if (sort == AT_BOWMAN || sort == AT_COMPOSITE_BOWMAN
        || sort == AT_CHARIOT_ARCHER) return 0;
    if (sort == AT_CLUBMAN || sort == AT_HOPLITE || sort == AT_BROADSWORDSMAN
        || sort == AT_CHARIOT || sort == AT_CAVALRY) return 1;
    return -1;
}

/* ---------- 建筑查询 ---------- */
//第一座已建成箭塔的中心块坐标,无则false
static bool findTowerCenter(const tagInfo& info, int& cx, int& cy)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        const tagBuilding& b = info.buildings[i];
        if (b.Type == BUILDING_ARROWTOWER && b.Percent >= 100) {
            cx = b.BlockDR + 1;
            cy = b.BlockUR + 1;
            return true;
        }
    }
    return false;
}
/* ---------- 建造链专用 ---------- */
//建造链选址基准:优先已建成仓库,其次已建成箭塔,都没有返回-1
static void getBuilderAnchor(const tagInfo& info, int& ax, int& ay)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == BUILDING_STOCK
            && info.buildings[i].Percent >= 100) {
            ax = info.buildings[i].BlockDR;
            ay = info.buildings[i].BlockUR;
            return;
        }
    }
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == BUILDING_ARROWTOWER
            && info.buildings[i].Percent >= 100) {
            ax = info.buildings[i].BlockDR;
            ay = info.buildings[i].BlockUR;
            return;
        }
    }
    ax = -1;
    ay = -1;
}
/* ---------- 建筑动作查询 ---------- */
//按SN取建筑当前动作编号,空闲为0;找不到返回-2
//内核 Project 就是 BuildingAction 传过去的编号,
//所以 Project 对上某科技的 action,就说明内核收下了这条研发指令
//upgradeAge 和 researchTech 都要用它,必须定义在两者之前
static int buildingProjectOf(const tagInfo& info, int sn)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].SN == sn) return info.buildings[i].Project;
    }
    return -2;
}
// =====================================================================
// 通用工具:坐标换算与指令节流
// =====================================================================
double UsrAI::blockLength()
{
    return (double)BLOCKSIDELENGTH;
}

double UsrAI::detailOf(int block)
{
    return (block + 0.5) * blockLength();
}

double UsrAI::distanceBlock(int x1, int y1, int x2, int y2)
{
    int dx = x1 - x2;
    int dy = y1 - y2;
    return sqrt((double)(dx * dx + dy * dy));
}

//距上次下令不足gap帧则跳过
bool UsrAI::canOrder(int sn, int gap)
{
    map<int,int>::iterator it = lastOrderFrame.find(sn);
    if (it == lastOrderFrame.end()) {
        return true;
    }
    return (g_relFrame - it->second >= gap);
}

void UsrAI::rememberOrder(int sn)
{
    lastOrderFrame[sn] = g_relFrame;
}

/* 带"卡住自愈"的移动下单,返回 true 表示已下发,调用方照旧 rememberOrder。
 * 内核 Core_List.cpp 里寻路失败会把 DR0/UR0 改写成单位当前位置,
 * 之后 updateMassage 的重寻路条件恒假,单位永久停在原地。
 * 关系又还在,新的 HumanMove 会被判 ACTION_INVALID_ISNTFREE 静默丢弃。
 * 对策:目标与上次完全相同、且本体确实没动时,把落点朝旁边偏开,
 * 让 DR0 != DR 成立,逼内核重算一次路径。
 * 单位已经在走的都原样下发。
 *
 * 修正(破二周期极限环):
 *   原实现用 lastDR(已带自愈偏移的值)去判 sameDest,于是
 *     N帧: 请求D → 存D            stuck=0
 *     N+1:  请求D, sameDest成立 → 发D+O, 存D+O, stuck=1
 *     N+2:  请求D ≠ 存的D+O     → 发D,   存D,   stuck=0  ← 清零
 *   如此两帧一循环,stuck 永远停在 1,永远不会触发"连续失败"的处理,
 *   单位就在 D 与 D±0.5格 之间无限抖动。现在改为与 lastReqDR/lastReqUR
 *   (调用方请求的原始目标)比较,stuck 才能真累加。
 * 累加后:偏开距离随失败次数放大(第2次→1.0格,第4次→2.0格),连续失败 6 次即返回 false。
 */
bool UsrAI::moveOrder(const tagInfo& info, int sn, double dr, double ur)
{
    double bx = -1.0, by = -1.0, cdr = -1.0, cur = -1.0;
    bool found = false;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        if (info.farmers[i].SN == sn) {
            const tagFarmer& f = info.farmers[i];
            bx = f.BlockDR; by = f.BlockUR; cdr = f.DR; cur = f.UR;
            found = true; break;
        }
    }
    if (!found) {
        for (unsigned int i = 0; i < info.armies.size(); i++) {
            if (info.armies[i].SN == sn) {
                const tagArmy& a = info.armies[i];
                bx = a.BlockDR; by = a.BlockUR; cdr = a.DR; cur = a.UR;
                found = true; break;
            }
        }
    }
    if (!found) return false;               //单位已不在本帧快照里,本帧不下单

    MoveRelexState& st = moveRelex[sn];
    //★ 关键:sameDest 必须与"调用方请求的目标"比,不能与"上次实际下发的目标"比。
    //  原实现拿 lastDR(已带自愈偏移)来比 → 下一帧请求与被偏移后的值不等 →
    //  落到 else 把 stuck 清零 → 再下一帧又偏移……形成二周期极限环:
    //  单位永远在 D 与 D±0.5格 之间来回,stuck 恒为 1,永远涨不到 20,
    //  实测 26~31 个单位同帧无限抖动、军队 10 分钟零位移。
    bool sameDest = (st.valid
                     && fabs(st.lastReqDR - dr) < 0.5
                     && fabs(st.lastReqUR - ur) < 0.5);
    bool noMove = (st.valid
                   && fabs(cdr - st.DR) < 0.5
                   && fabs(cur - st.UR) < 0.5
                   && (int)bx == st.blockX
                   && (int)by == st.blockY);

    if (sameDest && noMove) {
        //同目标且原地不动,多半命中内核那条空转路径,偏开半格重试。
        //偏开距离随失败次数放大:小偏移用来挤过贴身碰撞,大偏移用来绕开被围死的落点
        double half = blockLength() * 0.5;
        double scale = 1.0;
        if (st.stuck >= 4)       scale = 4.0;    //第 2 档:偏移 2.0 格
        else if (st.stuck >= 2)  scale = 2.0;    //第 1 档:偏移 1.0 格
        double ox = ((sn & 1) ? half : -half) * scale;   //SN 奇偶决定偏的方向,避免都往一边挤
        double oy = ((sn & 2) ? half : -half) * scale;
        double hi = (double)MAP_L * blockLength() - 1.0;
        dr += ox;
        ur += oy;
        if (dr < 1.0) dr = 1.0; else if (dr > hi) dr = hi;
        if (ur < 1.0) ur = 1.0; else if (ur > hi) ur = hi;
        st.stuck++;
        //只在三个档位点各打一条(2/4/6),既够定位又不会刷屏
        if (st.stuck == 2 || st.stuck == 4 || st.stuck == 6) {
            DebugText(QString("[移动自愈] 帧%1 单位%2 连续%3次原地重发,落点偏开%4格")
                      .arg(g_relFrame).arg(sn).arg(st.stuck)
                      .arg(half * scale / blockLength(), 0, 'f', 1));
        }
        //连续失败到上限:本次认输、不下单。返回 false 让调用方知道这个目标走不通
        //(调用方照旧 rememberOrder 的话节流不变,下一帧会再试)
        if (st.stuck >= 6) return false;
    } else {
        st.stuck = 0;
    }

    HumanMove(sn, dr, ur);
    //请求值只在"请求确实变了"时更新,否则保留原请求值,下一帧才能继续判出 sameDest
    if (!(sameDest && noMove)) {
        st.lastReqDR = dr;
        st.lastReqUR = ur;
    }
    st.lastDR = dr;
    st.lastUR = ur;
    st.DR = cdr;
    st.UR = cur;
    st.blockX = (int)bx;
    st.blockY = (int)by;
    st.valid = true;
    return true;
}
// =====================================================================
// 实体查询
// =====================================================================
int UsrAI::countBuilding(const tagInfo& info, int buildType)
{
    int num = 0;
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == buildType) num++;
    }
    return num;
}

int UsrAI::findBuilding(const tagInfo& info, int buildType)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == buildType
            && info.buildings[i].Percent >= 100) {
            return info.buildings[i].SN;
        }
    }
    return -1;
}

//按类型和块坐标找建筑,地基建成均可
const tagBuilding* UsrAI::findBuildingAt(const tagInfo& info, int buildType, int bx, int by)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == buildType
            && info.buildings[i].BlockDR == bx
            && info.buildings[i].BlockUR == by) {
            return &info.buildings[i];
        }
    }
    return NULL;
}

bool UsrAI::isBuildingBusy(const tagInfo& info, int sn)
{
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].SN == sn && info.buildings[i].Project != 0) {
            return true;
        }
    }
    return false;
}

int UsrAI::countArmy(const tagInfo& info, int armyType)
{
    int num = 0;
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        if (info.armies[i].Sort == armyType) num++;
    }
    return num;
}

//村民存在且空闲
bool UsrAI::isVillagerIdle(const tagInfo& info, int sn)
{
    const tagFarmer* f = getVillager(info, sn);
    return (f != NULL && f->NowState == HUMAN_STATE_IDLE);
}
// =====================================================================
// 敌人查询
// =====================================================================

//全图最近敌人(以细节坐标计算)
//参照点与候选都用细节坐标:参照点由调用方传入(阶段3传市镇中心 detailOf(townX)),
//候选直接用 tagArmy 的 DR/UR,不再退化成块坐标,免得同一格内外的先后判反。
//注:只取敌军,不含敌方农民与建筑。
int UsrAI::findNearestEnemy(const tagInfo& info, double fromDR, double fromUR, double maxRange,
                            int& outX, int& outY, double& outDR, double& outUR)
{
    int bestSN = -1;
    double bestD = 99999999.0;

    for (unsigned int i = 0; i < info.enemy_armies.size(); i++) {
        const tagArmy& e = info.enemy_armies[i];
        double ddx = fromDR - e.DR, ddy = fromUR - e.UR;
        double d = sqrt(ddx * ddx + ddy * ddy);     //细节坐标欧氏距离,与块距离同样的排序语义
        if (maxRange > 0.0 && d > maxRange) continue;
        if (bestSN < 0 || d < bestD) {
            bestD = d;
            bestSN = e.SN;
            outX = e.BlockDR;
            outY = e.BlockUR;
            outDR = e.DR;
            outUR = e.UR;
        }
    }
    return bestSN;
}

//按块中心距离取最近的敌方建筑,无则-1,作无敌军无农民时的兜底攻击目标
// =====================================================================
// 建筑选址
// =====================================================================
bool UsrAI::canBuildHere(const tagInfo& info, int x, int y, int size)
{
    //不超出地图
    if (x < 0 || y < 0 || x + size > 100 || y + size > 100) {
        return false;
    }
    //区域内全是已探明草地且高度一致
    int firstHeight = -999;
    for (int i = x; i < x + size; i++) {
        for (int j = y; j < y + size; j++) {
            const tagTerrain& t = (*info.theMap)[i][j];
            if (t.type == MAPPATTERN_UNKNOWN) return false;
            if (t.type != MAPPATTERN_GRASS) return false;
            if (firstHeight == -999) {
                firstHeight = t.height;
            } else if (t.height != firstHeight) {
                return false;
            }
        }
    }
    //不与己方建筑重叠
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        int bSize = buildingBlockSize(info.buildings[i].Type);
        if (overlapWithBuilding(info.buildings[i].BlockDR, info.buildings[i].BlockUR,
                                bSize, x, y, size)) {
            return false;
        }
    }
    //不与敌方建筑重叠
    for (unsigned int i = 0; i < info.enemy_buildings.size(); i++) {
        int bSize = buildingBlockSize(info.enemy_buildings[i].Type);
        if (overlapWithBuilding(info.enemy_buildings[i].BlockDR, info.enemy_buildings[i].BlockUR,
                                bSize, x, y, size)) {
            return false;
        }
    }
    //不与资源重叠,按真实占地判定,紧贴合法
    for (unsigned int i = 0; i < info.resources.size(); i++) {
        int rX = info.resources[i].BlockDR;
        int rY = info.resources[i].BlockUR;
        int rSize = resourceBlockSize(info.resources[i].Type);
        if (rX < x + size && rX + rSize > x && rY < y + size && rY + rSize > y) {
            return false;
        }
    }
    //不与村民及双方士兵重叠
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        int fX = info.farmers[i].BlockDR, fY = info.farmers[i].BlockUR;
        if (fX >= x && fX < x + size && fY >= y && fY < y + size) return false;
    }
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        int aX = info.armies[i].BlockDR, aY = info.armies[i].BlockUR;
        if (aX >= x && aX < x + size && aY >= y && aY < y + size) return false;
    }
    for (unsigned int i = 0; i < info.enemy_armies.size(); i++) {
        int aX = info.enemy_armies[i].BlockDR, aY = info.enemy_armies[i].BlockUR;
        if (aX >= x && aX < x + size && aY >= y && aY < y + size) return false;
    }
    return true;
}

//rMin到rMax环上找空地,四边逐格
bool UsrAI::findBuildPlaceRange(const tagInfo& info, int& x, int& y, int size,
                                int centerX, int centerY, int rMin, int rMax, bool outer)
{
    //outer=false由内向外取最近,true由外向内取最远
    int rStart = outer ? rMax : rMin;
    int rEnd = outer ? rMin : rMax;
    for (int r = rStart; outer ? r >= rEnd : r <= rEnd; r += outer ? -1 : 1) {
        for (int dx = -r; dx <= r; dx++) {
            if (canBuildHere(info, centerX + dx, centerY - r, size)) {
                x = centerX + dx; y = centerY - r; return true;
            }
        }
        for (int dx = -r; dx <= r; dx++) {
            if (canBuildHere(info, centerX + dx, centerY + r, size)) {
                x = centerX + dx; y = centerY + r; return true;
            }
        }
        for (int dy = -r; dy <= r; dy++) {
            if (canBuildHere(info, centerX - r, centerY + dy, size)) {
                x = centerX - r; y = centerY + dy; return true;
            }
        }
        for (int dy = -r; dy <= r; dy++) {
            if (canBuildHere(info, centerX + r, centerY + dy, size)) {
                x = centerX + r; y = centerY + dy; return true;
            }
        }
    }
    return false;
}

//4~18整圈搜索
bool UsrAI::findBuildPlace(const tagInfo& info, int& x, int& y, int size,
                           int centerX, int centerY, bool outer)
{
    return findBuildPlaceRange(info, x, y, size, centerX, centerY, 4, 18, outer);
}

//以开局房屋为基准,无则用市镇中心
void UsrAI::getBuildBase(int, int& bx, int& by)
{
    int tx = baseInfo.homeX, ty = baseInfo.homeY;
    if (tx < 0) { tx = townX; ty = townY; }
    bx = tx;
    by = ty;
}

//建造下单收尾
void UsrAI::orderBuild(const tagInfo& info, int sn, int buildingType, int bx, int by)
{
    HumanBuild(sn, buildingType, bx, by);
    rememberOrder(sn);
    villagerWork[sn] = WORK_BUILD;
}
// =====================================================================
// 经济:分工、采集、农田与建造
// =====================================================================
/* ---------- 前期经济总入口 ---------- */
void UsrAI::earlyEcon(const tagInfo& info)
{
    initialAssign(info);          //开局8人分工
    registerNewVillagers(info);   //新村民登记派活
    maintainGather(info);         //采集维护
    assignGoldMiners(info);       //派金矿工人
    deerHuntSM(info);             //猎鹿状态机
}
/* ---------- 开局分工与村民登记 ---------- */
//开局8人分工,离资源最远1人任第一任建造工,其余4人浆果3人砍树
void UsrAI::initialAssign(const tagInfo& info)
{
    if (econ.initDone) return;
    int startNum = 0;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        if (info.farmers[i].FarmerSort == 0) startNum++;
    }
    if (startNum < 8) return;
    //登记初始村民,算每人到最近浆果和树的距离
    std::vector<std::pair<double,int> > byBerry;
    std::map<int,double> woodDist;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.FarmerSort != 0) continue;
        econ.initialSN.insert(f.SN);
        double db = nearestResourceDist(info, f.BlockDR, f.BlockUR, RESOURCE_BUSH);
        double dw = nearestResourceDist(info, f.BlockDR, f.BlockUR, RESOURCE_TREE);
        byBerry.push_back(std::make_pair(db, f.SN));
        woodDist[f.SN] = dw;
    }
    std::set<int> chosen;
    //第一任建造工取两资源距离较小值最大者,即离资源最远的人
    int builderSN = -1;
    double worst = -1.0;
    for (std::map<int,double>::iterator it = woodDist.begin();
         it != woodDist.end(); ++it) {
        double db = 0.0;
        for (unsigned int i = 0; i < byBerry.size(); i++) {
            if (byBerry[i].second == it->first) { db = byBerry[i].first; break; }
        }
        double farOf = (db < it->second) ? db : it->second;
        if (farOf > worst) {
            worst = farOf;
            builderSN = it->first;
        }
    }
    econ.firstBuilderSN = builderSN;
    if (builderSN >= 0) {
        chosen.insert(builderSN);
        villagerWork[builderSN] = WORK_BUILD;
    }
    //离浆果最近4人
    std::sort(byBerry.begin(), byBerry.end());
    std::vector<int> berryTeam;
    for (int i = 0; i < 4 && i < (int)byBerry.size(); i++) {
        if (chosen.count(byBerry[i].second) > 0) continue;
        chosen.insert(byBerry[i].second);
        berryTeam.push_back(byBerry[i].second);
    }
    //其余按离树距离取前3
    std::vector<std::pair<double,int> > byWood;
    for (std::map<int,double>::iterator it = woodDist.begin();
         it != woodDist.end(); ++it) {
        if (chosen.count(it->first) == 0) {
            byWood.push_back(std::make_pair(it->second, it->first));
        }
    }
    std::sort(byWood.begin(), byWood.end());
    std::vector<int> woodTeam;
    for (int i = 0; i < 3 && i < (int)byWood.size(); i++) {
        chosen.insert(byWood[i].second);
        woodTeam.push_back(byWood[i].second);
    }
    //下令
    std::set<int> berrySkip;
    for (unsigned int i = 0; i < berryTeam.size(); i++) {
        assignNearestResource(info, berryTeam[i], RESOURCE_BUSH, WORK_BERRY, false, false, 2, &berrySkip);
    }
    std::set<int> woodSkip;
    for (unsigned int i = 0; i < woodTeam.size(); i++) {
        assignNearestResource(info, woodTeam[i], RESOURCE_TREE, WORK_WOOD, false, false, 2, &woodSkip);
    }
    //开局8人按SN升序登记编号S1~S8,输出时靠 initialSN 区分前缀S
    int sIdx = 0;
    for (std::set<int>::iterator it = econ.initialSN.begin(); it != econ.initialSN.end(); ++it) {
        econ.newIndex[*it] = ++sIdx;
    }
    econ.initDone = true;
}

//登记新村民,按出生序号派活
void UsrAI::registerNewVillagers(const tagInfo& info)
{
    //本帧已分配资源,防同帧多个新村民被派到同一块
    std::set<int> skipThisFrame;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.FarmerSort != 0) continue;
        if (econ.initialSN.count(f.SN) > 0) continue;
        if (econ.newIndex.count(f.SN) > 0) continue;
        econ.newBornCount++;
        econ.newIndex[f.SN] = econ.newBornCount;
        int bornIdx = econ.newBornCount;
        DebugText(QString("[村民] 帧%1 编号%2 产生成功 (SN=%3)")
                  .arg(g_relFrame).arg(bornIdx).arg(f.SN));
        if (bornIdx == 1 || bornIdx == 2) {
            assignNearestResource(info, f.SN, RESOURCE_BUSH, WORK_BERRY, false, true, 2, &skipThisFrame);
        } else if (bornIdx == 3) {
            huntSt.hunter3SN = f.SN;
            huntSt.phase = HUNT_GOTO;
            villagerWork[f.SN] = WORK_DEER;     //占位等待,不被征召
        } else if (bornIdx == 4) {
            huntSt.hunter4SN = f.SN;
            villagerWork[f.SN] = WORK_DEER;
        } else if (bornIdx >= 5 && bornIdx <= 8) {
            huntSt.carcassGatherers.insert(f.SN);
            villagerWork[f.SN] = WORK_DEER;
            // 出生即下达命令:有尸体直接采,无尸体去锚点附近待命
            bool hasCarcass = false;
            for (unsigned int j = 0; j < info.resources.size(); j++) {
                if (info.resources[j].Type == RESOURCE_GAZELLE
                    && info.resources[j].Blood <= 0
                    && info.resources[j].Cnt > 0) {
                    hasCarcass = true;
                    break;
                }
            }
            if (hasCarcass && canOrder(f.SN, 15)) {
                std::set<int> skip;
                reassignCarcass(info, f, skip);
            } else if (huntSt.herdAnchorX >= 0 && canOrder(f.SN, 15)) {
                if (moveOrder(info, f.SN, detailOf(huntSt.herdAnchorX), detailOf(huntSt.herdAnchorY))) rememberOrder(f.SN);
            }
        } else if (bornIdx == 9) {
            builder.villagerSN = f.SN;
            builder.phase = BUILDER_MARKET;
            villagerWork[f.SN] = WORK_BUILD;
        } else {
            assignNearestResource(info, f.SN, RESOURCE_TREE, WORK_WOOD, false, true, 2, &skipThisFrame);
        }
    }
}
/* ---------- 村民生产与时代升级 ---------- */
void UsrAI::makeVillager(const tagInfo& info)
{
    int centerSN = findBuilding(info, BUILDING_CENTER);
    if (centerSN < 0) return;
    /* 让路:升级时代被判食物不足时,先停产人攒够升级粮,到期自动恢复产人。
     * 用局内帧比较而不是自减,免得一帧内多次唤醒 AI 时把计数多扣。 */
    bool ageYield = (ageYieldUntil >= 0 && g_relFrame < ageYieldUntil);
    if (ageYieldUntil >= 0 && !ageYield) ageYieldUntil = -1;
    /* 只在市镇中心空闲时下单。不用"上次下令后 600 帧内不许再下"的节流:
     * 那节流只有在下单真被内核执行时才有用,单子被丢掉或排到别人后面,
     * 产人就被锁死 600 帧,OJ 端点实测空窗 5600 帧、人口长期停在 10。
     * 空闲窗口里可能连发多条同 SN 指令,内核 manageOrder 对同一个 SN 只留最后一条,
     * 所以多发既不耗材也不会重复出人。 */
    if (isBuildingBusy(info, centerSN)) return;
    int villagerNum = 0;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        if (info.farmers[i].FarmerSort == 0) villagerNum++;
    }
    if (villagerNum < TARGET_VILLAGER_TOTAL
        && info.Meat >= BUILDING_CENTER_CREATEFARMER_FOOD
        && info.Human_Num + 1 <= info.Human_MaxNum
        && !ageYield) {
        BuildingAction(centerSN, BUILDING_CENTER_CREATEFARMER);
        rememberOrder(centerSN);
    }
}

void UsrAI::upgradeAge(const tagInfo& info)
{
    int centerSN = findBuilding(info, BUILDING_CENTER);
    if (centerSN < 0) return;

    /* ---------- 探针:升级门槛逐层判定 ----------
     * 本函数只在"已经是工具时代"时才推进(见下方门槛2),所以它不负责石器→工具。
     * 这条日志每 AGE_PROBE_INTERVAL 帧打一次,把每一层的实际取值列出来,
     * 用来判断升级链是卡在"没人下单""时代不对""资源不够"还是"前置建筑不够"。 */
    if (ageProbeFrame < 0 || g_relFrame - ageProbeFrame >= AGE_PROBE_INTERVAL) {
        ageProbeFrame = g_relFrame;
        int mk = countBuilding(info, BUILDING_MARKET);
        int st = countBuilding(info, BUILDING_STABLE);
        int rg = countBuilding(info, BUILDING_RANGE);
        int toolNum = (mk > 0 ? 1 : 0) + (st > 0 ? 1 : 0) + (rg > 0 ? 1 : 0);
        DebugText(QString("[升级门槛] 帧%1 文明阶段%2(石器0/工具1/铜器2/铁器3) 已升级%3 中心SN%4 | 食%5 需%6 金%7 需%8 前置数%9(市%10 马%11 靶%12) 中心忙%13 | 待确认单:%14")
                  .arg(g_relFrame).arg(info.civilizationStage)
                  .arg(hasAgeUp ? "是" : "否").arg(centerSN)
                  .arg(info.Meat).arg(BUILDING_CENTER_UPGRADE_BRONZEAGE_FOOD)
                  .arg(info.Gold).arg(BUILDING_CENTER_UPGRADE_BRONZEAGE_GOLD)
                  .arg(toolNum).arg(mk).arg(st).arg(rg)
                  .arg(isBuildingBusy(info, centerSN) ? "是" : "否")
                  .arg(agePendingFrame >= 0 ? QString("帧%1").arg(agePendingFrame) : QString("无")));
    }

    /* ---------- 1. 复核上一张升级单是否被内核接受 ---------- */
    if (!hasAgeUp && agePendingFrame >= 0) {
        if (info.civilizationStage > CIVILIZATION_TOOLAGE
            || buildingProjectOf(info, centerSN) == BUILDING_CENTER_UPGRADE) {
            hasAgeUp = true;                       //内核已收单并开工
            agePendingId = -1;
            agePendingFrame = -1;
            ageYieldUntil = -1;
        } else if (info.ins_ret.count(agePendingId) > 0) {
            int ret = info.ins_ret.find(agePendingId)->second;
            agePendingId = -1;
            agePendingFrame = -1;
            if (ret == ACTION_INVALID_RESOURCE) {
                ageYieldUntil = g_relFrame + AGE_YIELD_FRAMES;  //缺粮:让路产人,攒够再重发
            }
            //其它错误码如 ISNTFREE、人口满,按 AGE_ORDER_RETRY_GAP 间隔重发
        } else if (g_relFrame - agePendingFrame > TECH_CONFIRM_TIMEOUT) {
            agePendingId = -1;                     //查不到结果,判为丢失,重发
            agePendingFrame = -1;
        }
    }
    if (hasAgeUp) return;

    /* ---------- 2. 门槛 ---------- */
    if (info.civilizationStage != CIVILIZATION_TOOLAGE) return;
    if (info.Meat < BUILDING_CENTER_UPGRADE_BRONZEAGE_FOOD) return;
    if (BUILDING_CENTER_UPGRADE_BRONZEAGE_GOLD > 0
        && info.Gold < BUILDING_CENTER_UPGRADE_BRONZEAGE_GOLD) return;
    /* 内核 hasAgeUpgradeBuildings(TOOLAGE) 要求市场/靶场/马厩中 2 座已建,
     * 用 countBuilding 计数会带上未建成的,免得建成那一瞬列表快照滞后把闸门卡住 */
    int toolNum = 0;
    if (countBuilding(info, BUILDING_MARKET) > 0) toolNum++;
    if (countBuilding(info, BUILDING_STABLE) > 0) toolNum++;
    if (countBuilding(info, BUILDING_RANGE)  > 0) toolNum++;
    if (toolNum < 2) return;
    if (isBuildingBusy(info, centerSN)) return;
    if (agePendingFrame >= 0 && g_relFrame - agePendingFrame < AGE_ORDER_RETRY_GAP) return;

    /* ---------- 3. 下单并登记待确认 ---------- */
    agePendingId = BuildingAction(centerSN, BUILDING_CENTER_UPGRADE);
    agePendingFrame = g_relFrame;
    //升级已下单,农田/挖金上限放宽
    farmLimit = 10;
    goldCap = 4;
}
/* ---------- 资源分配 ---------- */
//按资源类型找最近存放点,浆果鹿走谷仓,树金走仓库,无则市镇中心
bool UsrAI::findDepositForResource(const tagInfo& info, int resType, int rx, int ry,
                                   int& outDX, int& outDY)
{
    int wantType = BUILDING_STOCK;
    if (resType == RESOURCE_BUSH || resType == RESOURCE_GAZELLE) wantType = BUILDING_GRANARY;
    int bestSN = -1;
    double bestD = 99999999.0;
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type != wantType
            || info.buildings[i].Percent < 100) continue;
        double d = distanceBlock(rx, ry, info.buildings[i].BlockDR, info.buildings[i].BlockUR);
        if (d < bestD) { bestD = d; bestSN = i; }
    }
    if (bestSN >= 0) {
        outDX = info.buildings[bestSN].BlockDR;
        outDY = info.buildings[bestSN].BlockUR;
        return true;
    }
    if (townX >= 0) { outDX = townX; outDY = townY; return true; }
    return false;
}

//分散择优:同工种按在采人数升序、评分次之挑资源,cap>0时跳过满员资源,无则-1
int UsrAI::pickResource(const tagInfo& info, int vbx, int vby, int resType,
                        int workType, bool deadOnly, bool considerDeposit,
                        int cap, std::set<int>* skip)
{
    //按工种统计各资源当前在采人数,供防拥挤
    std::map<int,int> load;
    for (unsigned int j = 0; j < info.farmers.size(); j++) {
        const tagFarmer& of = info.farmers[j];
        map<int,int>::iterator owit = villagerWork.find(of.SN);
        if (owit != villagerWork.end() && owit->second == workType
            && of.NowState != HUMAN_STATE_IDLE && of.WorkObjectSN > 0) {
            load[of.WorkObjectSN]++;
        }
    }
    //两遍扫描:第一遍带人数上限,全部满员则第二遍放开,避免村民永久空闲
    int passes = (cap > 0) ? 2 : 1;
    for (int pass = 0; pass < passes; pass++) {
        int bestSN = -1;
        int bestLoad = 999999;
        double bestScore = 99999999.0;
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            const tagResource& r = info.resources[i];
            if (r.Type != resType || r.Cnt <= 0) continue;
            if (deadOnly && r.Blood > 0) continue;
            //浆果5格内无已建成谷仓则不采
            if (resType == RESOURCE_BUSH
                && !buildingNearby(info, BUILDING_GRANARY, r.BlockDR, r.BlockUR, BERRY_GRANARY_RADIUS)) continue;
            //金矿7格内无已建成仓库则不采
            if (resType == RESOURCE_GOLD
                && !buildingNearby(info, BUILDING_STOCK, r.BlockDR, r.BlockUR, GOLD_STOCK_RADIUS)) continue;
            //本帧已分配给其他村民的资源跳过,防同帧重复派工
            if (skip != NULL && skip->count(r.SN) > 0) continue;
            //四正邻无草地则被资源包围,跳过,避免村民反复对其下令
            if (!resReachable(info, r)) {
                continue;
            }
            int n = load.count(r.SN) ? load[r.SN] : 0;
            //防拥挤:已达上限的资源跳过,第二遍放开
            if (pass == 0 && cap > 0 && n >= cap) continue;
            //评分取村民到资源的距离,considerDeposit时叠加资源到存放点的距离
            double score = distanceBlock(vbx, vby, r.BlockDR, r.BlockUR);
            if (considerDeposit) {
                int dx = 0, dy = 0;
                if (findDepositForResource(info, resType, r.BlockDR, r.BlockUR, dx, dy)) {
                    score += DEPOSIT_WEIGHT * distanceBlock(r.BlockDR, r.BlockUR, dx, dy);
                }
            }
            //主排序按在采人数,0人优先,次排序按距离评分
            if (n < bestLoad || (n == bestLoad && score < bestScore)) {
                bestLoad = n;
                bestScore = score;
                bestSN = r.SN;
            }
        }
        if (bestSN >= 0) return bestSN;
    }
    return -1;
}

//就近派同类资源,允许多人同一资源,返回资源SN
int UsrAI::assignNearestResource(const tagInfo& info, int villagerSN, int resType,
                                 int workType, bool requireDead, bool considerDeposit,
                                 int maxLoad, std::set<int>* skipThisFrame)
{
    const tagFarmer* vf = getVillager(info, villagerSN);
    int bestSN = pickResource(info, vf->BlockDR, vf->BlockUR, resType, workType,
                              requireDead, considerDeposit, maxLoad, skipThisFrame);
    if (bestSN < 0) return -1;
    HumanAction(villagerSN, bestSN);
    rememberOrder(villagerSN);
    villagerWork[villagerSN] = workType;
    if (skipThisFrame != NULL) {
        skipThisFrame->insert(bestSN);   //记录本帧已分配,防后续村民同帧抢同一块
    }
    return bestSN;
}

/* ---------- 采集维护 ---------- */
//鹿尸体重派,选人数最少最近的尸体,无尸体可采则转挖金或砍树
void UsrAI::reassignCarcass(const tagInfo& info, const tagFarmer& f, std::set<int>& skipThisFrame)
{
    //尸体按在采人数最少、距离最近挑,允许多人同一具
    if (assignNearestResource(info, f.SN, RESOURCE_GAZELLE, WORK_DEER,
                              true, false, 0, NULL) >= 0) return;
    //尸体验证:走到这里说明"没有可采的尸体"了,这是食物链断掉的第一现场
    if (carcassProbeFrame < 0 || g_relFrame - carcassProbeFrame >= FOOD_PROBE_INTERVAL) {
        carcassProbeFrame = g_relFrame;
        int carcass = 0;
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            if (info.resources[i].Type != RESOURCE_GAZELLE) continue;
            if (info.resources[i].Blood <= 0 && info.resources[i].Cnt > 0) carcass++;
        }
        DebugText(QString("[食物·鹿尸] 帧%1 村民SN%2 无尸可采(场上有余量尸体%3) → 转金或砍树 | 猎鹿阶段%4 已登记鹿%5")
                  .arg(g_relFrame).arg(f.SN).arg(carcass)
                  .arg(huntSt.phase).arg((int)huntSt.herdSN.size()));
    }
    //尸体采尽,挖金缺人转金,否则砍树
    //转金须金矿仓库已建成,之前先砍树
    if (builder.phase >= BUILDER_STABLE
        && (int)econ.goldMiners.size() < goldCap
        && assignNearestResource(info, f.SN, RESOURCE_GOLD, WORK_GOLD, false, true, 2, &skipThisFrame) >= 0) {
        econ.goldMiners.insert(f.SN);
    } else {
        assignNearestResource(info, f.SN, RESOURCE_TREE, WORK_WOOD, false, true, 2, &skipThisFrame);
    }
}

//浆果村民维护,市场建成且农田未达上限转建农田,否则续采,无浆果转砍树
void UsrAI::maintainBerryVillager(const tagInfo& info, const tagFarmer& f, std::set<int>& skipThisFrame)
{
    bool marketBuilt = (findBuilding(info, BUILDING_MARKET) >= 0);
    int farmCount = countBuilding(info, BUILDING_FARM);
    //探针:逐层列出这道闸的四个条件,定位浆果村民为什么不转种田
    bool condFarm   = (marketBuilt && farmCount < farmLimit);
    bool condStage  = condFarm && (gameStage < 2 || !hasWoodTech || houseBuildersDone
                                   || countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_BRONZE);
    bool condGap    = condStage && (g_relFrame - farmSt.lastConvertFrame >= 30);
    if (foodProbeFrame < 0 || g_relFrame - foodProbeFrame >= FOOD_PROBE_INTERVAL) {
        foodProbeFrame = g_relFrame;
        DebugText(QString("[食物·浆果] 帧%1 村民SN%2 | 市场建成%3 田%4/%5 → 建田条件%6 | 阶段条件%7 | 间隔条件%8 | 谷仓(%9,%10) 距上次转田%11帧")
                  .arg(g_relFrame).arg(f.SN)
                  .arg(marketBuilt ? "是" : "否").arg(farmCount).arg(farmLimit)
                  .arg(condFarm ? "过" : "卡").arg(condStage ? "过" : "卡").arg(condGap ? "过" : "卡")
                  .arg(farmSt.granaryX).arg(farmSt.granaryY)
                  .arg(g_relFrame - farmSt.lastConvertFrame));
    }
    if (marketBuilt && farmCount < farmLimit
        && (gameStage < 2 || !hasWoodTech || houseBuildersDone
            || countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_BRONZE)
        && g_relFrame - farmSt.lastConvertFrame >= 30) {
        //找地失败则就近采浆果,无浆果转砍树
        bool ok = startFarmForVillager(info, f.SN);   //仅为打日志留一份返回值,下面判据与原来相同
        if (!ok) {
            if (foodFailFrame < 0 || g_relFrame - foodFailFrame >= FOOD_PROBE_INTERVAL) {
                foodFailFrame = g_relFrame;
                DebugText(QString("[食物·浆果] 帧%1 村民SN%2 建田失败(找地/木材) → 退采浆果,无浆果则砍树")
                          .arg(g_relFrame).arg(f.SN));
            }
            if (assignNearestResource(info, f.SN, RESOURCE_BUSH, WORK_BERRY, false, true, 2, &skipThisFrame) < 0) {
                if (foodFailFrame < 0 || g_relFrame - foodFailFrame >= FOOD_PROBE_INTERVAL) {
                    foodFailFrame = g_relFrame;
                    DebugText(QString("[食物·浆果] 帧%1 村民SN%2 已无可采浆果 → 转砍树(食物生产归零)")
                              .arg(g_relFrame).arg(f.SN));
                }
                assignNearestResource(info, f.SN, RESOURCE_TREE, WORK_WOOD, false, true, 2, &skipThisFrame);
            }
        }
    } else {
        if (assignNearestResource(info, f.SN, RESOURCE_BUSH, WORK_BERRY, false, true, 2, &skipThisFrame) < 0) {
            if (foodFailFrame < 0 || g_relFrame - foodFailFrame >= FOOD_PROBE_INTERVAL) {
                foodFailFrame = g_relFrame;
                DebugText(QString("[食物·浆果] 帧%1 村民SN%2 建田闸未过且已无浆果 → 转砍树(食物生产归零)")
                          .arg(g_relFrame).arg(f.SN));
            }
            assignNearestResource(info, f.SN, RESOURCE_TREE, WORK_WOOD, false, true, 2, &skipThisFrame);
        }
    }
}

//采集维护,采集工种村民空闲即按工种重派
void UsrAI::maintainGather(const tagInfo& info)
{
    //本帧已分配的资源SN,防同帧多个空闲村民被派到同一块
    std::set<int> skipThisFrame;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.FarmerSort != 0) continue;
        map<int,int>::iterator wit = villagerWork.find(f.SN);
        int w = WORK_WOOD;    // 无记录或无工种的村民保底砍树
        if (wit != villagerWork.end()) {
            w = wit->second;
        }
        if (w != WORK_BERRY && w != WORK_WOOD && w != WORK_DEER && w != WORK_GOLD) continue;
        if (w == WORK_DEER && huntSt.phase < HUNT_KILL) continue;  //猎杀开始前无尸体,跳过
        if (f.NowState != HUMAN_STATE_IDLE) continue;
        if (!canOrder(f.SN, 15)) continue;
        if (w == WORK_BERRY) {
            maintainBerryVillager(info, f, skipThisFrame);
        } else if (w == WORK_WOOD) {
            //升级后农田未达上限,从伐木村民中抽调建田
            if (hasAgeUp) {
                bool marketBuilt = (findBuilding(info, BUILDING_MARKET) >= 0);
                int farmCount = countBuilding(info, BUILDING_FARM);
                if (marketBuilt && farmCount < farmLimit
                    && (gameStage < 2 || !hasWoodTech || houseBuildersDone
                        || countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_BRONZE)
                    && g_relFrame - farmSt.lastConvertFrame >= 30) {
                    if (startFarmForVillager(info, f.SN)) {
                        continue;
                    }
                }
            }
            assignNearestResource(info, f.SN, RESOURCE_TREE, WORK_WOOD, false, true, 2, &skipThisFrame);
        } else if (w == WORK_GOLD) {
            assignNearestResource(info, f.SN, RESOURCE_GOLD, WORK_GOLD, false, true, 2, &skipThisFrame);
        } else {
            reassignCarcass(info, f, skipThisFrame);
        }
    }
}
/* ---------- 猎鹿状态机 ---------- */
//GOTO阶段,#3赶往锚点#4跟随,两人就位转KILL
void UsrAI::huntGotoStep(const tagInfo& info, int h3bx, int h3by,
                         double h3dr, double h3ur)
{
    if (huntSt.herdAnchorX < 0) return;     //鹿未探明,逐帧等
    double d3 = distanceBlock(h3bx, h3by, huntSt.herdAnchorX, huntSt.herdAnchorY);
    if (d3 > 3.0 && canOrder(huntSt.hunter3SN, 15)) {
        if (moveOrder(info, huntSt.hunter3SN, detailOf(huntSt.herdAnchorX), detailOf(huntSt.herdAnchorY))) rememberOrder(huntSt.hunter3SN);
    }
    if (huntSt.hunter4SN < 0) return;
    int h4bx = 0, h4by = 0;
    farmerBlock(info, huntSt.hunter4SN, h4bx, h4by);   //#4必然存在
    if (canOrder(huntSt.hunter4SN, 15)) {
        if (moveOrder(info, huntSt.hunter4SN, h3dr, h3ur)) rememberOrder(huntSt.hunter4SN);
    }
    double d4 = distanceBlock(h3bx, h3by, h4bx, h4by);
    if (d3 < 1.0 && d4 < 1.0) {
        huntSt.phase = HUNT_KILL;
    }
}

//KILL阶段,选活体两人集火,目标失效才重选,射程内优先,全灭转BUILD
void UsrAI::huntKillStep(const tagInfo& info, int h3bx, int h3by,
                         double h3dr, double h3ur)
{
    //目标锁定:仅在无目标或目标已死时才重选
    const tagResource* cur = NULL;
    if (huntSt.currentDeerSN >= 0) {
        cur = findResourceBySN(info, huntSt.currentDeerSN);
        if (cur != NULL && cur->Blood <= 0) cur = NULL;
    }
    if (cur == NULL) {
        //射程内4格的鹿优先,否则取射程外最近,避免追打够不着的目标
        double range = (double)DIS_FARMER_HUNT * blockLength();
        double bestIn = 99999999.0, bestOut = 99999999.0;
        int bestInSN = -1, bestOutSN = -1;
        for (std::set<int>::iterator it = huntSt.herdSN.begin();
             it != huntSt.herdSN.end(); ++it) {
            const tagResource* r = findResourceBySN(info, *it);
            if (r == NULL || r->Blood <= 0) continue;
            double d = distanceBlock(h3bx, h3by, r->BlockDR, r->BlockUR);
            double dx = h3dr - r->DR, dy = h3ur - r->UR;
            if (sqrt(dx * dx + dy * dy) <= range) {
                if (d < bestIn) { bestIn = d; bestInSN = r->SN; }
            } else if (d < bestOut) {
                bestOut = d; bestOutSN = r->SN;
            }
        }
        huntSt.currentDeerSN = (bestInSN >= 0) ? bestInSN : bestOutSN;
    }
    int aliveNum = 0;
    for (std::set<int>::iterator it = huntSt.herdSN.begin();
         it != huntSt.herdSN.end(); ++it) {
        const tagResource* r = findResourceBySN(info, *it);
        if (r != NULL && r->Blood > 0) aliveNum++;
    }
    if (aliveNum == 0) {
        huntSt.phase = HUNT_BUILD;
        huntSt.currentDeerSN = -1;
        return;
    }
    if (huntSt.currentDeerSN >= 0) {
        if (canOrder(huntSt.hunter3SN, 15)) {
            HumanAction(huntSt.hunter3SN, huntSt.currentDeerSN);
            rememberOrder(huntSt.hunter3SN);
        }
        if (huntSt.hunter4SN >= 0 && canOrder(huntSt.hunter4SN, 15)) {
            HumanAction(huntSt.hunter4SN, huntSt.currentDeerSN);
            rememberOrder(huntSt.hunter4SN);
        }
    }
}

//BUILD阶段,#3选址建仓库#4协助修建,建成转GATHER,下单100帧无地基重试并复位
void UsrAI::huntBuildStockStep(const tagInfo& info)
{
    if (!huntSt.stockBuildOrdered) {
        if (info.Wood < BUILD_STOCK_WOOD) return;
        int bx = 0, by = 0;
        if (!findBuildPlaceRange(info, bx, by, 3, huntSt.herdAnchorX, huntSt.herdAnchorY, 1, 18)) return;
        HumanBuild(huntSt.hunter3SN, BUILDING_STOCK, bx, by);
        rememberOrder(huntSt.hunter3SN);
        huntSt.stockBuildX = bx;
        huntSt.stockBuildY = by;
        huntSt.stockBuildOrdered = true;
        huntSt.stockAssistOrdered = false;
        huntSt.stockOrderFrame = g_relFrame;
        villagerWork[huntSt.hunter3SN] = WORK_BUILD;
        //#3当帧创建的地基不在本帧info中,#4下一帧才能对地基下action协助修建
        return;
    }
    const tagBuilding* pb = findBuildingAt(info, BUILDING_STOCK,
                                          huntSt.stockBuildX, huntSt.stockBuildY);
    if (pb != NULL) {
        //#4协助修建,每多一个修建者每帧多一次update_Build
        if (!huntSt.stockAssistOrdered && huntSt.hunter4SN >= 0 && pb->Percent < 100) {
            HumanAction(huntSt.hunter4SN, pb->SN);
            rememberOrder(huntSt.hunter4SN);
            villagerWork[huntSt.hunter4SN] = WORK_BUILD;
            huntSt.stockAssistOrdered = true;
        }
        if (pb->Percent >= 100) {
            huntSt.phase = HUNT_GATHER;
            villagerWork[huntSt.hunter3SN] = WORK_DEER;
            if (huntSt.hunter4SN >= 0) villagerWork[huntSt.hunter4SN] = WORK_DEER;
        }
        return;
    }
    //100帧未见地基,重置后下帧重新选址
    if (huntSt.stockOrderFrame >= 0
        && g_relFrame - huntSt.stockOrderFrame > 100) {
        huntSt.stockBuildOrdered = false;
        huntSt.stockAssistOrdered = false;
        econ.goldMiners.clear();
        hasWoodTech = false;
        huntSt.stockOrderFrame = -1;
        villagerWork[huntSt.hunter3SN] = WORK_DEER;
        if (huntSt.hunter4SN >= 0) villagerWork[huntSt.hunter4SN] = WORK_DEER;
    }
}

//GATHER阶段,统计剩余尸体,全部采完转DONE,派活交给maintainGather
void UsrAI::huntGatherStep(const tagInfo& info)
{
    int carcassNum = 0;
    for (std::set<int>::iterator it = huntSt.herdSN.begin();
         it != huntSt.herdSN.end(); ++it) {
        const tagResource* r = findResourceBySN(info, *it);
        if (r != NULL && r->Blood <= 0 && r->Cnt > 0) carcassNum++;
    }
    if (carcassNum == 0) huntSt.phase = HUNT_DONE;
}

//猎鹿总控,定锚点登记鹿群,按阶段分派各step
void UsrAI::deerHuntSM(const tagInfo& info)
{
    if (huntSt.hunter3SN < 0) {
        //探针:3号猎手还没登记 → 整个猎鹿链没启动
        if (huntProbeFrame < 0 || g_relFrame - huntProbeFrame >= HUNT_PROBE_INTERVAL) {
            huntProbeFrame = g_relFrame;
            int vill = 0;
            for (unsigned int i = 0; i < info.farmers.size(); i++)
                if (info.farmers[i].FarmerSort == 0) vill++;
            DebugText(QString("[猎鹿] 帧%1 未启动:#3猎手SN未登记 | 村民%2 已登记新生%3")
                      .arg(g_relFrame).arg(vill).arg(econ.newBornCount));
        }
        return;
    }
    //探针:状态机当前阶段与鹿群统计
    if (huntProbeFrame < 0 || g_relFrame - huntProbeFrame >= HUNT_PROBE_INTERVAL) {
        huntProbeFrame = g_relFrame;
        int liveDeer = 0, carcass = 0;
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            if (info.resources[i].Type != RESOURCE_GAZELLE) continue;
            if (info.resources[i].Blood > 0) liveDeer++;
            else if (info.resources[i].Cnt > 0) carcass++;
        }
        DebugText(QString("[猎鹿] 帧%1 阶段%2(0无1赶路2猎杀3建仓4采尸5完成) 锚点(%3,%4) 已登记鹿%5 | 场上活鹿%6 尸体%7 | #3=%8 #4=%9 采尸队%10")
                  .arg(g_relFrame).arg(huntSt.phase)
                  .arg(huntSt.herdAnchorX).arg(huntSt.herdAnchorY)
                  .arg((int)huntSt.herdSN.size()).arg(liveDeer).arg(carcass)
                  .arg(huntSt.hunter3SN).arg(huntSt.hunter4SN)
                  .arg((int)huntSt.carcassGatherers.size()));
    }
    //锚点取离市镇中心最近活体鹿,只定一次
    if (huntSt.herdAnchorX < 0) {
        double best = 99999999.0;
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            const tagResource& r = info.resources[i];
            if (r.Type != RESOURCE_GAZELLE || r.Blood <= 0) continue;
            double d = distanceBlock(townX, townY, r.BlockDR, r.BlockUR);
            if (d < best) {
                best = d;
                huntSt.herdAnchorX = r.BlockDR;
                huntSt.herdAnchorY = r.BlockUR;
            }
        }
    }
    //锚点12格内的鹿永久登记
    if (huntSt.herdAnchorX >= 0) {
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            const tagResource& r = info.resources[i];
            if (r.Type != RESOURCE_GAZELLE) continue;
            if (distanceBlock(huntSt.herdAnchorX, huntSt.herdAnchorY,
                              r.BlockDR, r.BlockUR) <= 12.0) {
                huntSt.herdSN.insert(r.SN);
            }
        }
    }
    int h3bx = 0, h3by = 0;
    double h3dr = 0.0, h3ur = 0.0;
    farmerDetail(info, huntSt.hunter3SN, h3bx, h3by, h3dr, h3ur);   //#3必然存在
    //#3周围10格活体鹿补登记,不漏最近的鹿
    for (unsigned int i = 0; i < info.resources.size(); i++) {
        const tagResource& r = info.resources[i];
        if (r.Type != RESOURCE_GAZELLE || r.Blood <= 0) continue;
        if (distanceBlock(h3bx, h3by, r.BlockDR, r.BlockUR) <= 10.0) {
            huntSt.herdSN.insert(r.SN);
        }
    }
    switch (huntSt.phase) {
    case HUNT_GOTO:   huntGotoStep(info, h3bx, h3by, h3dr, h3ur); break;
    case HUNT_KILL:   huntKillStep(info, h3bx, h3by, h3dr, h3ur); break;
    case HUNT_BUILD:  huntBuildStockStep(info); break;
    case HUNT_GATHER: huntGatherStep(info); break;
    default: break;
    }
}
/* ---------- 农田 ---------- */
//找地建田,谷仓环4~10失败再试基地环4~12,成功true
bool UsrAI::startFarmForVillager(const tagInfo& info, int villagerSN)
{
    //首次记录谷仓坐标
    if (farmSt.granaryX < 0) {
        for (unsigned int i = 0; i < info.buildings.size(); i++) {
            if (info.buildings[i].Type == BUILDING_GRANARY) {
                farmSt.granaryX = info.buildings[i].BlockDR;
                farmSt.granaryY = info.buildings[i].BlockUR;
                break;
            }
        }
    }
    int bx = 0, by = 0;
    bool found = false;
    //优先谷仓四周4环
    if (farmSt.granaryX >= 0) {
        found = findBuildPlaceRange(info, bx, by, 3,
                                    farmSt.granaryX, farmSt.granaryY, 4, 4);
    }
    bool foundAtGranary = found;
    //再绕基地四周4环
    if (!found) {
        found = findBuildPlaceRange(info, bx, by, 3, townX, townY, 4, 4);
    }
    //探针:把"建田到底卡在哪一步"逐层打出来
    if (farmProbeFrame < 0 || g_relFrame - farmProbeFrame >= FOOD_PROBE_INTERVAL) {
        farmProbeFrame = g_relFrame;
        int granaryNum = countBuilding(info, BUILDING_GRANARY);
        int granaryDone = findBuilding(info, BUILDING_GRANARY) >= 0 ? 1 : 0;
        DebugText(QString("[食物·建田] 帧%1 村民SN%2 | 谷仓数%3(建成%4) 谷仓坐标(%5,%6) | 谷仓环找地%7 基地环找地%8 最终%9 | 木%10/%11 在建田位%12")
                  .arg(g_relFrame).arg(villagerSN)
                  .arg(granaryNum).arg(granaryDone)
                  .arg(farmSt.granaryX).arg(farmSt.granaryY)
                  .arg(foundAtGranary ? "成功" : "失败").arg(found ? "成功" : "失败")
                  .arg(found ? QString("(%1,%2)").arg(bx).arg(by) : QString("无"))
                  .arg(info.Wood).arg(BUILD_FARM_WOOD)
                  .arg((int)farmSt.buildSites.size()));
    }
    if (!found) return false;       //两处都放不下,下帧再试
    int key = bx * 100 + by;
    if (farmSt.buildSites.count(key)) return false;  //该位置已有在建田,本帧放弃
    /* 木材预检:木头不够时内核直接拒单并记一句"建造失败,当前资源不足",而 AI 只判断
     * "田数没到上限",就会把同一张单一直重下。OJ 端点刷出过 20 条同样坐标的失败日志,
     * 白占每帧指令条数。这里先看木头,不够就回去采集,下帧再看。 */
    if (info.Wood < BUILD_FARM_WOOD) return false;
    HumanBuild(villagerSN, BUILDING_FARM, bx, by);
    rememberOrder(villagerSN);
    farmSt.buildSites[key] = villagerSN;
    farmSt.lastConvertFrame = g_relFrame;
    villagerWork[villagerSN] = WORK_FARMBUILD;
    return true;
}

//在建农田维护,建成即耕种自己的田,下单150帧无地基退回浆果
void UsrAI::maintainFarmBuild(const tagInfo& info)
{
    map<int,int>::iterator it = farmSt.buildSites.begin();
    while (it != farmSt.buildSites.end()) {
        int key = it->first;
        int sn = it->second;
        int bx = key / 100, by = key % 100;
        ++it;
        const tagBuilding* pb = findBuildingAt(info, BUILDING_FARM, bx, by);
        if (pb != NULL) {
            if (pb->Percent >= 100) {
                //建成后耕种自己的农田
                HumanAction(sn, pb->SN);
                rememberOrder(sn);
                farmSt.ownSN[sn] = pb->SN;
                villagerWork[sn] = WORK_FARM;
                farmSt.buildSites.erase(key);
            }
            continue;
        }
        //下单150帧无地基,放弃该位置
        map<int,int>::iterator of = lastOrderFrame.find(sn);
        if (of != lastOrderFrame.end() && g_relFrame - of->second > 150) {
            farmSt.buildSites.erase(key);
            villagerWork[sn] = WORK_BERRY;
        }
    }
}

//固定耕种维护,空闲时对自己的农田重新下令
void UsrAI::maintainFarmWork(const tagInfo& info)
{
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        map<int,int>::iterator wit = villagerWork.find(f.SN);
        if (wit == villagerWork.end() || wit->second != WORK_FARM) continue;
        if (f.NowState != HUMAN_STATE_IDLE) continue;
        map<int,int>::iterator own = farmSt.ownSN.find(f.SN);
        if (own == farmSt.ownSN.end()) continue;
        bool ok = false;
        for (unsigned int j = 0; j < info.buildings.size(); j++) {
            if (info.buildings[j].SN == own->second
                && info.buildings[j].Percent >= 100) {
                ok = true;
                break;
            }
        }
        if (ok && canOrder(f.SN, 30)) {
            HumanAction(f.SN, own->second);
            rememberOrder(f.SN);
        } else if (!ok) {
            //田采尽或被摧毁则解绑,按浆果逻辑重建或转岗
            farmSt.ownSN.erase(own);
            villagerWork[f.SN] = WORK_BERRY;
            std::set<int> localSkip;
            maintainBerryVillager(info, f, localSkip);
        }
    }
}
/* ---------- 房屋建造 ---------- */
//阶段1,房屋补到4间,盖满后第一任建造工转伐木退役
void UsrAI::buildHouse(const tagInfo& info)
{
    if (econ.firstBuilderSN < 0 || econ.firstBuilderRetired) return;
    int sn = econ.firstBuilderSN;
    //房屋已盖满,转伐木退役
    if (countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_EARLY) {
        if (isVillagerIdle(info, sn)) {
            assignNearestResource(info, sn, RESOURCE_TREE, WORK_WOOD, false, true, 2);
            econ.firstBuilderRetired = true;
        }
        return;
    }
    if (!isVillagerIdle(info, sn)) return;      //上一间未盖完
    if (info.Wood < BUILD_HOUSE_WOOD) return;
    if (!canOrder(sn, 15)) return;
    int baseX = 0, baseY = 0, bx = 0, by = 0;
    getBuildBase(0, baseX, baseY);
    if (!findBuildPlaceRange(info, bx, by, 2, baseX, baseY, 0, 18)) return;
    orderBuild(info, sn, BUILDING_HOME, bx, by);
}

//下单升铜器后抽调2名伐木工专职建房到12间,满后转正常分配;房屋补满前暂停农田
void UsrAI::maintainHouseBuilders(const tagInfo& info)
{
    if (!hasAgeUp) return;
    int curHouse = countBuilding(info, BUILDING_HOME);

    //房屋已补满:2名建筑工转WORK_BERRY正常分配,标记任务完成
    if (curHouse >= WANT_HOUSE_BRONZE) {
        for (int i = 0; i < 2; i++) {
            if (houseBuilderSN[i] >= 0) {
                villagerWork[houseBuilderSN[i]] = WORK_BERRY;
                houseBuilderSN[i] = -1;
            }
        }
        houseBuildersDone = true;
        return;
    }

    //2人建房任务完成后,房屋被摧毁不重新抽调,由建造链工人负责补
    if (houseBuildersDone) return;

    //抽调空缺:从WORK_WOOD工种的空闲村民中选
    for (int i = 0; i < 2; i++) {
        if (houseBuilderSN[i] >= 0) continue;
        for (unsigned int j = 0; j < info.farmers.size(); j++) {
            const tagFarmer& f = info.farmers[j];
            if (f.FarmerSort != 0) continue;
            map<int,int>::iterator wit = villagerWork.find(f.SN);
            if (wit == villagerWork.end() || wit->second != WORK_WOOD) continue;
            if (f.NowState != HUMAN_STATE_IDLE) continue;
            bool already = false;
            for (int k = 0; k < 2; k++) {
                if (houseBuilderSN[k] == f.SN) { already = true; break; }
            }
            if (already) continue;
            houseBuilderSN[i] = f.SN;
            villagerWork[f.SN] = WORK_BUILD;
            break;
        }
    }

    //每帧检查建筑工,空闲时两人同时选址建房屋
    for (int i = 0; i < 2; i++) {
        int sn = houseBuilderSN[i];
        if (sn < 0) continue;
        if (!isVillagerIdle(info, sn)) continue;
        if (!canOrder(sn, 15)) continue;
        if (info.Wood < BUILD_HOUSE_WOOD) continue;
        int baseX = 0, baseY = 0, bx = 0, by = 0;
        getBuildBase(0, baseX, baseY);
        if (!findBuildPlaceRange(info, bx, by, 2, baseX, baseY, 0, 18)) continue;
        orderBuild(info, sn, BUILDING_HOME, bx, by);
    }
}
/* ---------- 金矿工人 ---------- */
void UsrAI::assignGoldMiners(const tagInfo& info)
{
    if ((int)econ.goldMiners.size() >= goldCap) return;
    if (builder.phase < BUILDER_STABLE) return;      //等金矿仓库建成
    int cand[8];
    int candNum = 0;
    cand[candNum++] = huntSt.hunter3SN;
    cand[candNum++] = huntSt.hunter4SN;
    for (std::set<int>::iterator it = huntSt.carcassGatherers.begin();
         it != huntSt.carcassGatherers.end(); ++it) {
        cand[candNum++] = *it;
    }
    for (int k = 0; k < candNum; k++) {
        int sn = cand[k];
        if (sn < 0 || econ.goldMiners.count(sn)) continue;
        if (!isVillagerIdle(info, sn)) continue;
        //每帧至多派1人
        if (assignNearestResource(info, sn, RESOURCE_GOLD, WORK_GOLD, false, true, 2) >= 0) {
            econ.goldMiners.insert(sn);
        }
        return;
    }
}
// =====================================================================
// 建造链:第二任建造工
// 市场 → 兵营 → 靶场 → 补2房 → 金矿旁仓库 → 马厩 → 补靶场至3座 → 补房屋至12间
//从工具时代贯穿到铜器时代,包揽军事建筑与后期房屋
// =====================================================================
void UsrAI::builderChain(const tagInfo& info)
{
    //探针:建造链当前阶段与阻塞点(链子停在某阶段不动就是这里看出来的)
    if (buildProbeFrame < 0 || g_relFrame - buildProbeFrame >= FOOD_PROBE_INTERVAL) {
        buildProbeFrame = g_relFrame;
        int homes = countBuilding(info, BUILDING_HOME);
        int mkt  = countBuilding(info, BUILDING_MARKET);
        int camp = countBuilding(info, BUILDING_ARMYCAMP);
        int rng  = countBuilding(info, BUILDING_RANGE);
        int stb  = countBuilding(info, BUILDING_STABLE);
        int stk  = countBuilding(info, BUILDING_STOCK);
        int grn  = countBuilding(info, BUILDING_GRANARY);
        int idlers = 0;
        for (unsigned int i = 0; i < info.farmers.size(); i++) {
            if (info.farmers[i].FarmerSort != 0) continue;
            if (info.farmers[i].NowState == HUMAN_STATE_IDLE) idlers++;
        }
        DebugText(QString("[建造链] 帧%1 阶段%2(=0未开 1市场 2兵营 3靶场 4补房 5金仓 6马厩 7补靶 8补房 9完成) 建造工SN=%3 选址(%4,%5) 下单帧%6 | 房%7 市%8 营%9 靶%10 厩%11 仓%12 谷%13 | 木%14 闲置村民%15")
                  .arg(g_relFrame).arg(builder.phase)
                  .arg(builder.villagerSN).arg(builder.buildX).arg(builder.buildY)
                  .arg(builder.orderFrame)
                  .arg(homes).arg(mkt).arg(camp).arg(rng).arg(stb).arg(stk).arg(grn)
                  .arg(info.Wood).arg(idlers));
    }
    if (builder.villagerSN < 0 || builder.phase == BUILDER_DONE) return;
    const tagFarmer* me = getVillager(info, builder.villagerSN);
    if (me == NULL) return;
    int mebx = me->BlockDR, meby = me->BlockUR;

    //链条末段补房屋,补到12间后转补靶场
    if (builder.phase == BUILDER_HOUSE && countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_BRONZE) {
        builder.phase = BUILDER_COLLAGE;
        builder.buildX = builder.buildY = -1;
        builder.orderFrame = -1;
        return;
    }
    //补靶场阶段:已够3座则直接完成
    if (builder.phase == BUILDER_COLLAGE && countBuilding(info, BUILDING_RANGE) >= 3) {
        builder.phase = BUILDER_DONE;
        return;
    }

    //靶场后先补2间房,进入阶段时记录基数
    if (builder.phase == BUILDER_HOUSE_EARLY && builder.houseEarlyBase < 0) {
        builder.houseEarlyBase = countBuilding(info, BUILDING_HOME);
    }

    //本步期望建筑类型与尺寸
    int wantType = -1;
    int size = 3;
    if (builder.phase == BUILDER_MARKET) {
        wantType = BUILDING_MARKET;
    } else if (builder.phase == BUILDER_CAMP) {
        wantType = BUILDING_ARMYCAMP;
    } else if (builder.phase == BUILDER_RANGE) {
        wantType = BUILDING_RANGE;
    } else if (builder.phase == BUILDER_HOUSE_EARLY) {
        wantType = BUILDING_HOME;
        size = 2;
    } else if (builder.phase == BUILDER_GOLDSTOCK) {
        wantType = BUILDING_STOCK;
    } else if (builder.phase == BUILDER_STABLE) {
        wantType = BUILDING_STABLE;
    } else if (builder.phase == BUILDER_COLLAGE) {
        wantType = BUILDING_RANGE;   //复用此阶段补靶场到3座
    } else if (builder.phase == BUILDER_HOUSE) {
        wantType = BUILDING_HOME;
        size = 2;
    }

    //本步建筑出现和建成检查
    if (builder.buildX >= 0) {
        const tagBuilding* pb = findBuildingAt(info, wantType, builder.buildX, builder.buildY);
        if (pb != NULL) {
            if (pb->Percent >= 100) {
                if (builder.phase == BUILDER_MARKET) {
                    builder.marketX = builder.buildX;
                    builder.marketY = builder.buildY;
                    builder.phase++;
                } else if (builder.phase == BUILDER_RANGE) {
                    builder.phase++;
                } else if (builder.phase == BUILDER_HOUSE_EARLY) {
                    //靶场后先补2间房,达到基数+2才进入下一阶段
                    if (countBuilding(info, BUILDING_HOME) >= builder.houseEarlyBase + 2) {
                        builder.phase++;
                    }
                } else if (builder.phase == BUILDER_HOUSE) {
                    //房屋阶段循环建,达到12间后转补靶场到3座
                    if (countBuilding(info, BUILDING_HOME) >= WANT_HOUSE_BRONZE) {
                        builder.phase = BUILDER_COLLAGE;
                    }
                } else if (builder.phase == BUILDER_COLLAGE) {
                    //补靶场到3座,够了才完成
                    if (countBuilding(info, BUILDING_RANGE) >= 3) {
                        builder.phase = BUILDER_DONE;
                    }
                } else if (builder.phase == BUILDER_STABLE) {
                    builder.phase = BUILDER_HOUSE;
                } else {
                    builder.phase++;
                }
                builder.buildX = builder.buildY = -1;
                builder.orderFrame = -1;
            }
            return;
        }
        //下单150帧无地基,换址重下
        if (builder.orderFrame >= 0 && g_relFrame - builder.orderFrame > 150) {
            builder.buildX = builder.buildY = -1;
            builder.orderFrame = -1;
        }
    }
    if (builder.buildX >= 0) return;

    //铜器时代前不建马厩,原地等待
    if (builder.phase == BUILDER_STABLE && gameStage < 2) return;

    //BUILDER_HOUSE补房屋,BUILDER_DONE后房屋被摧毁到12间以下时由AIThink重新激活

    //木材预检
    int needWood = buildWoodCost(wantType);
    if (info.Wood < needWood) return;

    //分阶段选址
    int bx = 0, by = 0;
    bool found = false;
    if (builder.phase == BUILDER_MARKET) {
        //市场外推,距锚点28~32环
        int anchorX = 0, anchorY = 0;
        getBuilderAnchor(info, anchorX, anchorY);
        if (anchorX < 0) { anchorX = townX; anchorY = townY; }
        found = findBuildPlaceRange(info, bx, by, size, anchorX, anchorY, 28, 32);
    } else if (builder.phase == BUILDER_GOLDSTOCK) {
        //金矿仓库,选离#9最近的金矿作圆心
        int goldX = -1, goldY = -1;
        double best = 99999999.0;
        int goldTotal = 0;                          //全部已探明金矿(含已采尽)
        int goldEmpty = 0;                          //其中 Cnt<=0 的,会被过滤掉
        int goldUnreach = 0;                        //其中四正邻被堵死、不能建仓的
        for (unsigned int i = 0; i < info.resources.size(); i++) {
            const tagResource& r = info.resources[i];
            if (r.Type != RESOURCE_GOLD) continue;
            goldTotal++;
            if (r.Cnt <= 0) { goldEmpty++; continue; }
            if (!resReachable(info, r)) goldUnreach++;
            double d = distanceBlock(mebx, meby, r.BlockDR, r.BlockUR);
            if (d < best) {
                best = d;
                goldX = r.BlockDR;
                goldY = r.BlockUR;
            }
        }
        if (goldX >= 0) {
            found = findBuildPlaceRange(info, bx, by, size, goldX, goldY, 2, 10);
        }
        //探针:金矿仓库选址的阻塞点。
        //"找地失败"= 以最近金矿为圆心、2~10 环内没有任何合法落点
        //(地形非草地/高低不平/与已有建筑重叠/未探索),所以建不出仓。
        //据此可区分三种阻塞:没有已探明金矿 / 金矿全被堵死 / 有金矿但周围没空地。
        if (goldProbeFrame < 0 || g_relFrame - goldProbeFrame >= FOOD_PROBE_INTERVAL) {
            goldProbeFrame = g_relFrame;
            DebugText(QString("[金矿·选址] 帧%1 阶段%2 建造工SN=%3 块(%4,%5) | 已探明金矿%6(采尽%7 被堵%8) 最近金矿%9 距离%10格 | 锚点(%11,%12) 环2~10 找地%13 → 最终(%14,%15)")
                      .arg(g_relFrame).arg(builder.phase)
                      .arg(builder.villagerSN).arg(mebx).arg(meby)
                      .arg(goldTotal).arg(goldEmpty).arg(goldUnreach)
                      .arg(goldX >= 0 ? QString("(%1,%2)").arg(goldX).arg(goldY) : QString("无"))
                      .arg(goldX >= 0 ? QString::number(best, 'f', 1) : QString("-"))
                      .arg(goldX).arg(goldY)
                      .arg(found ? "成功" : "失败")
                      .arg(bx).arg(by));
        }
    } else if (builder.phase == BUILDER_STABLE) {
        //马厩以市场为基准,市场未建成回退getBuilderAnchor
        int anchorX = 0, anchorY = 0;
        if (builder.marketX >= 0) {
            anchorX = builder.marketX;
            anchorY = builder.marketY;
        } else {
            getBuilderAnchor(info, anchorX, anchorY);
            if (anchorX < 0) { anchorX = townX; anchorY = townY; }
        }
        found = findBuildPlaceRange(info, bx, by, size, anchorX, anchorY, 4, 16);
    } else if (builder.marketX >= 0
               && (wantType == BUILDING_ARMYCAMP || wantType == BUILDING_RANGE)) {
        //兵营与靶场选址以市场为基准
        found = findBuildPlaceRange(info, bx, by, size, builder.marketX, builder.marketY, 2, 10);
    } else {
        //余下房屋以金矿仓库或开局箭塔为基准4~16环
        int anchorX = 0, anchorY = 0;
        getBuilderAnchor(info, anchorX, anchorY);
        if (anchorX < 0) { anchorX = townX; anchorY = townY; }
        found = findBuildPlaceRange(info, bx, by, size, anchorX, anchorY, 4, 16);
    }
    if (!found) return;
    orderBuild(info, builder.villagerSN, wantType, bx, by);
    builder.buildX = bx;
    builder.buildY = by;
    builder.orderFrame = g_relFrame;
}
// =====================================================================
// 科技研究
// =====================================================================
/* ---------- 科技表 ---------- */
//科技成本键:工艺、犁、弓兵鳞甲这几个二级科技与一级共用同一建筑动作,
//内核靠 getActLevel 推进到链上第二节点,所以成本不能靠 action 区分,单列此键。
enum TechCostKey {
    TCOST_COMPOSITE = 1,      //复合弓
    TCOST_WOOD,               //木材加工,一级
    TCOST_CRAFT,              //工艺,二级
    TCOST_FARM,               //驯养动物,一级
    TCOST_PLOW,               //犁,二级
    TCOST_ARCHER_DEF,         //弓兵护甲,一级
    TCOST_ARCHER_SCALE,       //弓兵鳞甲,二级
    TCOST_GOLD,               //金矿开采
    TCOST_LOGISTICS,          //后勤学
    TCOST_WHEEL               //车轮,村民移速+30%
};
//一条科技:标记/所需建筑/研发动作/成本键/前置标记/要求阶段
//成本宏 RuntimeConfig_* 是运行时函数,写进 static const 表会静态初始化成 0,
//所以成本不入表,在 researchTech 里按 costKey 现取,见 techCost。
struct TechItem {
    bool UsrAI::* flag;     //已研标记,成员指针,置真后不再重研
    int   buildType;        //研该科技所需建筑
    int   action;           //建筑研发指令;二级科技与一级同值,内核按等级推进
    int   costKey;          //取成本用的键,见 TechCostKey
    bool UsrAI::* preFlag;  //前置科技标记,成员指针,nullptr 表示没前置
    int   minStage;         //要求 gameStage 不低于此值,1 = 开局即可
};
//取一条科技的成本,0 表示不要求该资源;运行时展开配置宏,避免静态初始化取 0
static void techCost(const TechItem& t, int& food, int& wood, int& gold)
{
    food = wood = gold = 0;
    switch (t.costKey) {
    case TCOST_COMPOSITE:
        food = BUILDING_RANGE_UPGRADE_COMPOSITE_BOW_FOOD;
        wood = BUILDING_RANGE_UPGRADE_COMPOSITE_BOW_WOOD;
        break;
    case TCOST_WOOD:
        food = BUILDING_MARKET_WOOD_UPGRADE_FOOD;
        wood = BUILDING_MARKET_WOOD_UPGRADE_WOOD;
        break;
    case TCOST_CRAFT:
        food = BUILDING_MARKET_CRAFT_UPGRADE_FOOD;
        wood = BUILDING_MARKET_CRAFT_UPGRADE_WOOD;
        break;
    case TCOST_FARM:
        food = BUILDING_MARKET_FARM_UPGRADE_FOOD;
        wood = BUILDING_MARKET_FARM_UPGRADE_WOOD;
        break;
    case TCOST_PLOW:
        food = BUILDING_MARKET_PLOW_UPGRADE_FOOD;
        wood = BUILDING_MARKET_PLOW_UPGRADE_WOOD;
        break;
    case TCOST_ARCHER_DEF:
        food = BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER_FOOD;
        break;
    case TCOST_ARCHER_SCALE:
        food = BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER_2_FOOD;
        gold = BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER_2_GOLD;
        break;
    case TCOST_GOLD:
        food = BUILDING_MARKET_GOLD_UPGRADE_FOOD;
        wood = BUILDING_MARKET_GOLD_UPGRADE_WOOD;
        break;
    case TCOST_LOGISTICS:
        food = BUILDING_ARMYCAMP_RESEARCH_LOGISTICS_FOOD;
        gold = BUILDING_ARMYCAMP_RESEARCH_LOGISTICS_GOLD;
        break;
    case TCOST_WHEEL:
        food = BUILDING_MARKET_WHEEL_UPGRADE_FOOD;
        wood = BUILDING_MARKET_WHEEL_UPGRADE_WOOD;
        break;
    default:
        break;
    }
}

//取一条科技的中文名与等级,调试输出用;名字对应 TechCostKey
static void techNameOf(const TechItem& t, QString& name, int& level)
{
    switch (t.costKey) {
    case TCOST_COMPOSITE:     name = "复合弓";     level = 2; break;
    case TCOST_WOOD:          name = "木材加工";   level = 1; break;
    case TCOST_CRAFT:         name = "工艺";       level = 2; break;
    case TCOST_FARM:          name = "驯养动物";   level = 1; break;
    case TCOST_PLOW:          name = "犁";         level = 2; break;
    case TCOST_ARCHER_DEF:    name = "弓兵护甲";   level = 1; break;
    case TCOST_ARCHER_SCALE:  name = "弓兵鳞甲";   level = 2; break;
    case TCOST_GOLD:          name = "金矿开采";   level = 1; break;
    case TCOST_LOGISTICS:     name = "后勤学";     level = 1; break;
    case TCOST_WHEEL:         name = "车轮";       level = 1; break;
    default:                  name = "未知科技";   level = 0; break;
    }
}

//取一条科技所需建筑的中文名,调试输出用
static QString techBuildNameOf(int buildType)
{
    switch (buildType) {
    case BUILDING_RANGE:    return "靶场";
    case BUILDING_MARKET:   return "市场";
    case BUILDING_STOCK:    return "仓库";
    case BUILDING_ARMYCAMP: return "兵营";
    default:                return "建筑";
    }
}

//按科技表逐条尝试研究,每条成功率取决于资源与建筑空闲;本帧下单一条即返回,防同帧同建筑被去重
void UsrAI::researchTech(const tagInfo& info)
{
    //顺序即优先级:一级在前、对应二级紧随;二级另靠 preFlag 保证一级已下单
    static const TechItem techTable[] = {
        {&UsrAI::hasCompositeTech,     BUILDING_RANGE,    BUILDING_RANGE_UPGRADE_COMPOSITE_BOW,   TCOST_COMPOSITE,     nullptr,           2},
        {&UsrAI::hasWoodTech,          BUILDING_MARKET,   BUILDING_MARKET_WOOD_UPGRADE,           TCOST_WOOD,          nullptr,           1},
        {&UsrAI::hasCraftTech,         BUILDING_MARKET,   BUILDING_MARKET_WOOD_UPGRADE,           TCOST_CRAFT,         &UsrAI::hasWoodTech,      2},
        {&UsrAI::hasFarmTech,          BUILDING_MARKET,   BUILDING_MARKET_FARM_UPGRADE,           TCOST_FARM,          nullptr,           2},
        {&UsrAI::hasPlowTech,          BUILDING_MARKET,   BUILDING_MARKET_FARM_UPGRADE,           TCOST_PLOW,          &UsrAI::hasFarmTech,      2},
        {&UsrAI::hasArcherDefTech,     BUILDING_STOCK,    BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER,  TCOST_ARCHER_DEF,    nullptr,           2},
        {&UsrAI::hasArcherScaleTech,   BUILDING_STOCK,    BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER,  TCOST_ARCHER_SCALE,  &UsrAI::hasArcherDefTech, 2},
        {&UsrAI::hasGoldTech,          BUILDING_MARKET,   BUILDING_MARKET_GOLD_UPGRADE,           TCOST_GOLD,          nullptr,           2},
        {&UsrAI::hasLogistics,         BUILDING_ARMYCAMP, BUILDING_ARMYCAMP_RESEARCH_LOGISTICS,   TCOST_LOGISTICS,     nullptr,           2},
        {&UsrAI::hasWheelTech,         BUILDING_MARKET,   BUILDING_MARKET_WHEEL_UPGRADE,        TCOST_WHEEL,         nullptr,           2},
    };
    static const int TECH_TABLE_NUM = (int)(sizeof(techTable) / sizeof(techTable[0]));
    //同一条科技反复"下单后等不到开工确认"时的退避:避免一条下不动的科技每 30 帧重发
    static int techRetryCool[TECH_TABLE_NUM] = {0};
    static int techRetryCnt[TECH_TABLE_NUM] = {0};

    /* ================= 待确认单的复核 =================
     * 判据按优先级走:先看 ins_ret 回执,那就是内核的执行结果,最可靠;
     * 回执查不到再看 Project 是否等于该 action,作为回执被挤掉时的兜底;
     * 两条都够不着又超时,就当这张单被拒或丢了,退避一下重发。
     * 受理后进入"在研中",等 Project 离开该 action 才算研成并置标志。
     * 这里不再用"有没有科技在研"这种全局标志:techRunning 作为全局单例时,
     *   只要有一条科技挂在在研中,别的建筑上的科技即使已开工也永远置不上标志,
     *   只能空转到超时,OJ 端点靶场的复合弓就是这么卡的。 */
    if (techPendingIdx >= 0) {
        const TechItem& p = techTable[techPendingIdx];
        int idx = techPendingIdx;
        int proj = buildingProjectOf(info, techPendingSN);
        bool resolved = techResolved[idx];

        // 1) 还没受理:看回执
        if (!resolved && techPendingInsId >= 0 && info.ins_ret.count(techPendingInsId) > 0) {
            int ret = info.ins_ret.find(techPendingInsId)->second;
            if (ret == ACTION_SUCCESS) {
                resolved = true;
                techResolved[idx] = true;
                techRunningIdx[idx] = techPendingSN;
                techRetryCnt[idx] = 0;
                techRetryCool[idx] = 0;
            }
            techPendingInsId = -1;      //有回执就不再查它
        }
        // 2) 还没受理:回执查不到时用 Project 兜底
        if (!resolved && proj == p.action) {
            resolved = true;
            techResolved[idx] = true;
            techRunningIdx[idx] = techPendingSN;
            techRetryCnt[idx] = 0;
            techRetryCool[idx] = 0;
        }
        // 3) 已受理:Project 离开该 action = 动作结束,此刻才算研成并置标志
        if (resolved) {
            techInProgress[idx] = true;
            int runSN = techRunningIdx[idx];
            int runProj = (runSN == techPendingSN) ? proj : buildingProjectOf(info, runSN);
            if (runProj != p.action) {
                this->*(p.flag) = true;                 //研成,置真
                QString tn;
                int tl = 0;
                techNameOf(p, tn, tl);
                DebugText(QString("[科技] 帧%1 研成 %2(%3级) 于SN%4 | 余 食%5 木%6 金%7")
                          .arg(g_relFrame).arg(tn).arg(tl).arg(runSN)
                          .arg(info.Meat).arg(info.Wood).arg(info.Gold));
                techResolved[idx] = false;
                techInProgress[idx] = false;
                techRunningIdx[idx] = -1;
                techPendingIdx = -1;
                techPendingSN = -1;
                techPendingFrame = -1;
                techPendingInsId = -1;
            }
        }
        // 4) 受理失败且超时:退避后重发
        if (!resolved && g_relFrame - techPendingFrame > TECH_CONFIRM_TIMEOUT) {
            techRetryCnt[idx]++;
            int cool = AGE_ORDER_RETRY_GAP * (1 << (techRetryCnt[idx] < 6 ? techRetryCnt[idx] : 6));
            if (cool > 30000) cool = 30000;
            techRetryCool[idx] = g_relFrame + cool;
            techPendingIdx = -1;
            techPendingSN = -1;
            techPendingFrame = -1;
            techPendingInsId = -1;
        }
        //待确认单还在等回执或等动作结束时不下新单,免得同建筑的新单被去重吞掉
        if (techPendingIdx >= 0) return;
    }
    /* ============ 复合弓优先快车道,不可抢占 ============
     * 表里复合弓排在 index 0,也是贵的一条,180 食加 100 木,
     * 而排它后面的弓兵护甲只要 100 食、金矿开采只要 120 食。
     * 主循环遇到钱不够就 continue 到下一条,AI 一攒到 100 食先研掉便宜的,
     * 食物再也攒不到 180。观察到的下单顺序是
     * 弓兵护甲、金矿开采、驯养动物、后勤学、车轮、犁,复合弓被无限期往后压。
     * 所以给复合弓一条优先权:阶段到了、靶场建成、攒到一半成本之后,
     *   钱够就本帧直接下单跳过整张表,谁也别抢;
     *   还差一点就本帧不研别的科技,把资源留着给复合弓,
     *   但只让到"还差一半"为止,免得整棵科技树被长期封住。 */
    if (gameStage >= techTable[0].minStage && !(this->*(techTable[0].flag))) {
        int snRange = findBuilding(info, techTable[0].buildType);
        if (snRange >= 0) {
            int f0 = 0, w0 = 0, g0 = 0;
            techCost(techTable[0], f0, w0, g0);
            bool earlyCool = (techRetryCool[0] > 0 && g_relFrame < techRetryCool[0]);
            if (!techResolved[0] && !techInProgress[0] && !earlyCool) {
                bool afford = (info.Meat >= f0 && info.Wood >= w0 && info.Gold >= g0
                               && !isBuildingBusy(info, snRange));
                bool saving = (info.Meat * 2 >= f0 && info.Wood * 2 >= w0
                               && info.Gold * 2 >= g0);
                if (afford) {
                    int insId = BuildingAction(snRange, techTable[0].action);
                    {
                        QString on;
                        int ol = 0;
                        techNameOf(techTable[0], on, ol);
                        DebugText(QString("[科技下单] 帧%1 下 %2(%3级) 于SN%4 | 食%5 木%6 金%7 [快车道]")
                                  .arg(g_relFrame).arg(on).arg(ol).arg(snRange)
                                  .arg(info.Meat).arg(info.Wood).arg(info.Gold));
                    }
                    techPendingIdx = 0;
                    techPendingSN = snRange;
                    techPendingFrame = g_relFrame;
                    techPendingInsId = insId;
                    techResolved[0] = false;
                    return;
                }
                if (saving) return;   //攒资源期间不研究别的科技,避免又把食物花掉
            }
        }
    }

    for (int i = 0; i < TECH_TABLE_NUM; i++) {
        const TechItem& t = techTable[i];
        if (techInProgress[i]) continue;             //本条已在研,等它研完
        if (techRetryCool[i] > 0 && g_relFrame < techRetryCool[i]) continue;   //退避中
        if (this->*(t.flag)) continue;               //已研
        if (t.preFlag && !(this->*(t.preFlag))) continue;      //前置科技未研
        if (gameStage < t.minStage) continue;        //阶段未到
        int food = 0, wood = 0, gold = 0;
        techCost(t, food, wood, gold);
        if (info.Meat < food) continue;
        if (wood > 0 && info.Wood < wood) continue;
        if (gold > 0 && info.Gold < gold) continue;
        int sn = findBuilding(info, t.buildType);
        if (sn < 0 || isBuildingBusy(info, sn)) continue;
        int insId = BuildingAction(sn, t.action);
        //下单留痕:两端对照这一行就能看出"某科技到底有没有下过单、下单时资源多少"
        {
            QString on;
            int ol = 0;
            techNameOf(t, on, ol);
            DebugText(QString("[科技下单] 帧%1 下 %2(%3级) 于SN%4 | 食%5 木%6 金%7")
                      .arg(g_relFrame).arg(on).arg(ol).arg(sn)
                      .arg(info.Meat).arg(info.Wood).arg(info.Gold));
        }
        //不立即置真:改记待确认,下一帧凭 ins_ret 回执或 Project 判定是否被受理
        techPendingIdx = i;
        techPendingSN = sn;
        techPendingFrame = g_relFrame;
        techPendingInsId = insId;
        techResolved[i] = false;                     //本条重新开始确认
        return;                     //本帧已下单,防止同帧同建筑被去重
    }
}

// =====================================================================
// 造兵
// =====================================================================
/* ---------- 配方表 ---------- */
struct ArmyRecipe {
    int buildingType;       //生产建筑
    int unitSort;           //兵种
    int cap;                //该兵种上限
    int minStage;           //要求gameStage不低于minStage
    int food, wood, gold, stone;   //成本,0表示不要求
    int action;             //建筑生产指令
    bool needCompositeTech; //需复合弓科技
};

//铜器时代专用配方:先出5个投石兵,满员后转复合弓兵海+1侦察兵
static const ArmyRecipe armyRecipesBronze[] = {
    //兵营投石兵,铜器先出5个,对复合弓/战车弓有+2特殊攻击
    {BUILDING_ARMYCAMP, AT_SLINGER, SLINGER_FIRST_NUM, 2,
     BUILDING_ARMYCAMP_CREATE_SLINGER_FOOD, 0, 0, BUILDING_ARMYCAMP_CREATE_SLINGER_STONE,
     BUILDING_ARMYCAMP_CREATE_SLINGER, false},
    //靶场复合弓兵,主力,不断训练
    {BUILDING_RANGE, AT_COMPOSITE_BOWMAN, 999, 2,
     BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN_FOOD, 0, BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN_GOLD, 0,
     BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN, true},
    //马厩侦察兵,只造1个
    {BUILDING_STABLE, AT_SCOUT, 1, 2,
     BUILDING_STABLE_CREATE_SCOUT_FOOD, 0, 0, 0,
     BUILDING_STABLE_CREATE_SCOUT, false}
};
static const int ARMY_RECIPE_BRONZE_NUM = (int)(sizeof(armyRecipesBronze) / sizeof(armyRecipesBronze[0]));

//阶段3反攻专用配方:只产靶场复合弓兵,不断训练不设上限
//(已取消侦察骑兵:阶段3不再派骑兵探路,改由全队向角点集结后整体推进)
static const ArmyRecipe armyRecipesS3[] = {
    //靶场复合弓兵,需复合弓科技,不断训练
    {BUILDING_RANGE, AT_COMPOSITE_BOWMAN, 999, 3,
     BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN_FOOD, 0, BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN_GOLD, 0,
     BUILDING_RANGE_CREATE_COMPOSITE_BOWMAN, true}
};
static const int ARMY_RECIPE_S3_NUM = (int)(sizeof(armyRecipesS3) / sizeof(armyRecipesS3[0]));
/* ---------- 生产与训练 ---------- */
//按单条配方生产
//取该类型第一座空闲的已建成建筑下单,多座可并行生产
bool UsrAI::tryProduce(const tagInfo& info, const ArmyRecipe& r)
{
    if (gameStage < r.minStage) return false;
    if (r.needCompositeTech && !hasCompositeTech) return false;
    if (countArmy(info, r.unitSort) >= r.cap) return false;
    if (info.Meat < r.food) return false;
    if (r.gold > 0 && info.Gold < r.gold) return false;
    if (r.stone > 0 && info.Stone < r.stone) return false;
    //第一座已建成且空闲的生产建筑
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        const tagBuilding& b = info.buildings[i];
        if (b.Type != r.buildingType) continue;
        if (b.Percent < 100) continue;      //地基未建成
        if (b.Project != 0) continue;       //正在生产或研发,换下一座
        BuildingAction(b.SN, r.action);
        return true;
    }
    return false;
}

void UsrAI::makeArmy(const tagInfo& info)
{
    /* ---------- 探针:造兵闸门逐层判定 ----------
     * 注意 gameStage==1(石器)时本函数什么都不造:最后那段只在 gameStage==2 才走。
     * 所以升级链一卡,造兵链也跟着全停。这条日志把这层因果关系打出来。 */
    if (armyProbeFrame < 0 || g_relFrame - armyProbeFrame >= ARMY_PROBE_INTERVAL) {
        armyProbeFrame = g_relFrame;
        int wA = WANT_ARMY_W1;
        if (g_relFrame >= ARMY_W2_FRAME) wA = WANT_ARMY_W2;
        if (g_relFrame >= ARMY_W3_FRAME) wA = WANT_ARMY_W3;
        int amp = countBuilding(info, BUILDING_ARMYCAMP);
        int rng = countBuilding(info, BUILDING_RANGE);
        int stb = countBuilding(info, BUILDING_STABLE);
        const char* why = "未到任何分支";
        if (g_relFrame >= STAGE3_FRAME) {
            why = (info.Human_Num < info.Human_MaxNum - 1) ? "阶段3:人口未满→试造" : "阶段3:人口已满→停";
        } else if (info.Human_Num + 1 > info.Human_MaxNum) {
            why = "人口已满";
        } else if ((int)info.armies.size() >= wA) {
            why = "兵力已达 wantArmy";
        } else if (gameStage != 2) {
            why = "阶段非2(石器阶段不造兵):升级链卡住则此项恒定";
        } else {
            why = "阶段2:试造中";
        }
        DebugText(QString("[造兵门槛] 帧%1 阶段%2 armies%3/%4 人口%5/%6 | 兵营%7 靶场%8 马厩%9 复合弓科技%10 | 食%11 金%12 石%13 | 判定:%14")
                  .arg(g_relFrame).arg(gameStage)
                  .arg((int)info.armies.size()).arg(wA)
                  .arg(info.Human_Num).arg(info.Human_MaxNum)
                  .arg(amp).arg(rng).arg(stb)
                  .arg(hasCompositeTech ? "有" : "无")
                  .arg(info.Meat).arg(info.Gold).arg(info.Stone)
                  .arg(QString::fromUtf8(why)));
    }

    //24000帧后反攻阶段,人口低于上限-1就不间断训练复合弓兵;
    //不受wantArmy约束,唯一闸门是人口,配方门槛由tryProduce把关
    if (g_relFrame >= STAGE3_FRAME) {
        if (info.Human_Num < info.Human_MaxNum - 1) {
            for (int i = 0; i < ARMY_RECIPE_S3_NUM; i++) {
                if (tryProduce(info, armyRecipesS3[i])) {
                    return;
                }
            }
        }
        return;
    }

    if (info.Human_Num + 1 > info.Human_MaxNum) return;
    int wantArmy = WANT_ARMY_W1;
    if (g_relFrame >= ARMY_W2_FRAME) wantArmy = WANT_ARMY_W2;
    if (g_relFrame >= ARMY_W3_FRAME) wantArmy = WANT_ARMY_W3;
    if ((int)info.armies.size() >= wantArmy) return;
    //阶段2铜器:先出5个投石兵,满员后才开复合弓兵分支
    if (gameStage == 2) {
        //兵营已建成且投石兵未满员时,复合弓兵让路
        //加兵营可用守卫,兵营被拆也不会卡死整条造兵链
        bool slingerFirst = (countArmy(info, AT_SLINGER) < SLINGER_FIRST_NUM
                             && findBuilding(info, BUILDING_ARMYCAMP) >= 0);
        for (int i = 0; i < ARMY_RECIPE_BRONZE_NUM; i++) {
            if (slingerFirst && armyRecipesBronze[i].unitSort == AT_COMPOSITE_BOWMAN) {
                continue;
            }
            if (tryProduce(info, armyRecipesBronze[i])) return;
        }
        return;
    }
}
// =====================================================================
// 军事:跟随、箭塔与阶段3反攻
// =====================================================================
/* ---------- 阶段2:兵力在祭司周围集结 ---------- */
//锚点用祭司坐标,网格沿用阶段3 slotPoint,列距1格、行距2格
void UsrAI::stage2RallyByPriest(const tagInfo& info, int priestX, int priestY)
{
    std::vector<int> ids;
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        int sort = info.armies[i].Sort;
        if (sort == AT_PRIEST || sort == AT_SCOUT) continue;
        ids.push_back(info.armies[i].SN);
    }
    std::sort(ids.begin(), ids.end());
    double tolDetail = STAGE2_REGROUP_TOL * blockLength();
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        int sort = a.Sort;
        if (sort == AT_PRIEST || sort == AT_SCOUT) continue;
        if (s2ArcSettled.find(a.SN) != s2ArcSettled.end()) continue;
        int idx = (int)(std::lower_bound(ids.begin(), ids.end(), a.SN) - ids.begin());
        int tx = 0, ty = 0;
        slotPoint(priestX, priestY, idx, tx, ty);
        double tdr = detailOf(tx), tur = detailOf(ty);
        double ddx = a.DR - tdr, ddy = a.UR - tur;
        double dSlot = sqrt(ddx * ddx + ddy * ddy);
        if (dSlot <= tolDetail) { s2ArcSettled.insert(a.SN); s2ArcJoinFrame.erase(a.SN); continue; }
        map<int,int>::iterator jf = s2ArcJoinFrame.find(a.SN);
        if (jf == s2ArcJoinFrame.end()) { s2ArcJoinFrame[a.SN] = g_relFrame; jf = s2ArcJoinFrame.find(a.SN); }
        else if (g_relFrame - jf->second > STAGE2_REGROUP_TIMEOUT) {
            s2ArcSettled.insert(a.SN); s2ArcJoinFrame.erase(a.SN); continue;
        }
        if (canOrder(a.SN, STAGE2_ORDER_GAP)) { if (moveOrder(info, a.SN, tdr, tur)) rememberOrder(a.SN); }
    }
}
/* ---------- 通用:跟随祭司与迎敌 ---------- */
void UsrAI::armyFight(const tagInfo& info)
{
    //进入阶段3后一律交给 armyCounterAttack:
    //祭司周边集结已挪到那边(受 STAGE3_PRIEST_RALLY_END 限制),这里不再重复跑,
    //否则两处都会对同一批单位下移动令,同帧指令被内核按SN去重,只剩后者。
    if (gameStage == 3) {
        armyCounterAttack(info);
        return;
    }
    int priestSN = -1, priestX = 0, priestY = 0;
    double priestDR = 0.0, priestUR = 0.0;
    findPriest(info, priestSN, priestX, priestY, priestDR, priestUR);

    //收集祭司30格内敌方军队,坐标与SN对齐
    std::vector<int> enemyList;
    std::vector<int> eX;
    std::vector<int> eY;
    for (unsigned int j = 0; j < info.enemy_armies.size(); j++) {
        int bx = info.enemy_armies[j].BlockDR;
        int by = info.enemy_armies[j].BlockUR;
        if (distanceBlock(priestX, priestY, bx, by) <= 30.0) {
            enemyList.push_back(info.enemy_armies[j].SN);
            eX.push_back(bx);
            eY.push_back(by);
        }
    }
    //无军队时补敌方建筑
    if (enemyList.empty()) {
        for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
            int bx = info.enemy_buildings[j].BlockDR;
            int by = info.enemy_buildings[j].BlockUR;
            if (distanceBlock(priestX, priestY, bx, by) <= 30.0) {
                enemyList.push_back(info.enemy_buildings[j].SN);
                eX.push_back(bx);
                eY.push_back(by);
            }
        }
    }

    if (enemyList.empty()) {
        if (gameStage == 2) { stage2RallyByPriest(info, priestX, priestY); return; }
        //阶段1无敌人时,兵力以2格半径在祭司周围随机分布
        for (unsigned int i = 0; i < info.armies.size(); i++) {
            const tagArmy& army = info.armies[i];
            if (army.Sort == AT_PRIEST || army.Sort == AT_SCOUT) continue;
            if (army.NowState != HUMAN_STATE_IDLE) continue;
            //以SN为种子取角度与半径,摊在祭司周围
            double angle = (army.SN % 360) * 3.14159265 / 180.0;
            double radius = 1.5 + (army.SN % 6) * 0.1;
            int ox = (int)round(radius * cos(angle));
            int oy = (int)round(radius * sin(angle));
            int tx = clampBlock(priestX + ox, 1, 98);
            int ty = clampBlock(priestY + oy, 1, 98);
            if (distanceBlock(army.BlockDR, army.BlockUR, tx, ty) > 2.0
                && canOrder(army.SN, 60)) {
                if (moveOrder(info, army.SN, detailOf(tx), detailOf(ty))) rememberOrder(army.SN);
            }
        }
        return;
    }

    //按距祭司15格把敌人分成近敌组与远敌组,近敌组优先
    std::vector<int> nearSN, farSN, nearX, farX, nearY, farY;
    for (unsigned int j = 0; j < enemyList.size(); j++) {
        if (distanceBlock(priestX, priestY, eX[j], eY[j]) <= 15.0) {
            nearSN.push_back(enemyList[j]);
            nearX.push_back(eX[j]);
            nearY.push_back(eY[j]);
        } else {
            farSN.push_back(enemyList[j]);
            farX.push_back(eX[j]);
            farY.push_back(eY[j]);
        }
    }
    //有近敌时全员只打近敌,近敌无人时才落回远敌
    std::vector<int>& tSN = nearSN.empty() ? farSN : nearSN;
    std::vector<int>& tX = nearSN.empty() ? farX : nearX;
    std::vector<int>& tY = nearSN.empty() ? farY : nearY;

    //有敌人时第k个可动兵打列表第k%敌人数,均摊目标,25~30格提前出击
    int k = 0;
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& army = info.armies[i];
        if (army.Sort == AT_PRIEST || army.Sort == AT_SCOUT) continue;
        if (army.NowState != HUMAN_STATE_IDLE && army.NowState != HUMAN_STATE_WALKING) continue;
        int idx = k % (int)tSN.size();
        double d = distanceBlock(army.BlockDR, army.BlockUR, tX[idx], tY[idx]);
        if (d <= 25.0) {
            //25格内:正常攻击
            if (canOrder(army.SN, 8)) {
                HumanAction(army.SN, tSN[idx]);
                rememberOrder(army.SN);
            }
        } else if (d <= 30.0) {
            //25~30格:提前出击,主动向敌人移动靠近
            if (canOrder(army.SN, 30)) {
                if (moveOrder(info, army.SN, detailOf(tX[idx]), detailOf(tY[idx]))) rememberOrder(army.SN);
            }
        }
        //超过30格:不处理,保持随机分布
        k++;
    }
}
/* ---------- 箭塔防守 ---------- */
int UsrAI::findTowerTarget(const tagInfo& info,
                           double towerDR, double towerUR, double rangeLimit)
{
    //收集射程内候选,按帧轮换
    std::vector<int> cand;
    for (unsigned int j = 0; j < info.enemy_armies.size(); j++) {
        double d = fabs(towerDR - info.enemy_armies[j].DR)
                 + fabs(towerUR - info.enemy_armies[j].UR);
        if (d <= rangeLimit) {
            cand.push_back(info.enemy_armies[j].SN);
        }
    }
    //无军队活目标时才把建筑纳入轮换
    if (cand.empty()) {
        for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
            double d = fabs(towerDR - (info.enemy_buildings[j].BlockDR + 1.5) * blockLength())
                     + fabs(towerUR - (info.enemy_buildings[j].BlockUR + 1.5) * blockLength());
            if (d <= rangeLimit) {
                cand.push_back(info.enemy_buildings[j].SN);
            }
        }
    }
    if (cand.empty()) {
        return -1;
    }
    //按游标取目标,打完游标加1,遍历后循环
    int idx = towerCursor % (int)cand.size();
    towerCursor = idx + 1;
    return cand[idx];
}

void UsrAI::towerFight(const tagInfo& info)
{
    const double rangeBlocks = double(DIS_ARROWTOWER);
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        const tagBuilding& building = info.buildings[i];
        if (building.Type != BUILDING_ARROWTOWER) continue;
        if (building.Percent < 100) continue;
        //不卡Project,每35帧重派,轮换候选目标
        if (!canOrder(building.SN, TOWER_ROTATE_FRAME)) continue;
        double towerDR = (building.BlockDR + 1) * blockLength();
        double towerUR = (building.BlockUR + 1) * blockLength();
        double rangeLimit = rangeBlocks * blockLength();
        int targetSN = findTowerTarget(info, towerDR, towerUR, rangeLimit);
        if (targetSN < 0) continue;
        HumanAction(building.SN, targetSN);
        rememberOrder(building.SN);
    }
}
/* ---------- 阶段3工具 ---------- */
//发出INS_CANCEL,这是唯一能刹住单位的方式
void UsrAI::cancelAction(int sn)
{
    AddToIns(instruction(INS_CANCEL, sn, 0));
    rememberOrder(sn);
}

//离市镇中心最远的角点,夹到1~98
void UsrAI::farCorner(int& outX, int& outY)
{
    const int px[4] = {1, 98, 1, 98};
    const int py[4] = {1, 1, 98, 98};
    int bestIdx = 0;
    double bestD = -1.0;
    for (int i = 0; i < 4; i++) {
        double d = distanceBlock(townX, townY, px[i], py[i]);
        if (d > bestD) { bestD = d; bestIdx = i; }
    }
    outX = px[bestIdx];
    outY = py[bestIdx];
}

//阶段3补建关键建筑,每帧至多一个
void UsrAI::ensureKeyBuildings(const tagInfo& info)
{
    //马厩必须有
    if (countBuilding(info, BUILDING_STABLE) == 0) {
        if (info.Wood >= buildWoodCost(BUILDING_STABLE)) {
            int workerSN = -1;
            for (unsigned int t = 0; t < info.farmers.size(); t++) {
                if (isVillagerIdle(info, info.farmers[t].SN)) {
                    workerSN = info.farmers[t].SN;
                    break;
                }
            }
            if (workerSN < 0) return;
            int bx = 0, by = 0, baseX = 0, baseY = 0;
            getBuildBase(BUILDING_STABLE, baseX, baseY);
            if (findBuildPlace(info, bx, by, buildingBlockSize(BUILDING_STABLE), baseX, baseY, true)) {
                orderBuild(info, workerSN, BUILDING_STABLE, bx, by);
            }
        }
        return;
    }
    //靶场补到4座
    if (countBuilding(info, BUILDING_RANGE) < 4) {
        if (info.Wood >= buildWoodCost(BUILDING_RANGE)) {
            int workerSN = -1;
            for (unsigned int t = 0; t < info.farmers.size(); t++) {
                if (isVillagerIdle(info, info.farmers[t].SN)) {
                    workerSN = info.farmers[t].SN;
                    break;
                }
            }
            if (workerSN < 0) return;
            int bx = 0, by = 0, baseX = 0, baseY = 0;
            bool ok = false;
            if (builder.marketX >= 0) {
                //阶段3补靶场选址以市场为基准
                ok = findBuildPlaceRange(info, bx, by, buildingBlockSize(BUILDING_RANGE),
                                         builder.marketX, builder.marketY, 2, 10);
            } else {
                getBuildBase(BUILDING_RANGE, baseX, baseY);
                ok = findBuildPlace(info, bx, by, buildingBlockSize(BUILDING_RANGE), baseX, baseY, true);
            }
            if (ok) {
                orderBuild(info, workerSN, BUILDING_RANGE, bx, by);
            }
        }
    }
}
/* ---------- 阶段3总控 ---------- */
//阶段3总控:人口闸门一开就打,不再等集结。
//集结改由祭司周边网格承担(stage2RallyByPriest),只到 STAGE3_PRIEST_RALLY_END 帧为止。
void UsrAI::armyCounterAttack(const tagInfo& info)
{
    //出发条件:人口首次达上限-1。内核填满点在半人口槽再加2,人口恒停在49;
    //锁存不解除,交火中掉人口也继续打,避免部队集体收手
    if (!s3ArmyReady && info.Human_Num >= info.Human_MaxNum - 1) {
        s3ArmyReady = true;
        DebugText(QString("[阶段3] 帧%1 人口%2/%3 达上限-1,开始推进")
                  .arg(g_relFrame).arg(info.Human_Num).arg(info.Human_MaxNum));
    }
    stage3Retreat(info);            //弓兵近敌后撤,必须在交战分派之前,免得刚下的后撤令被覆盖
    if (s3ArmyReady) {
        //RELFRAME 之前先按祭司周边集结:祭司走到哪,部队跟到哪
        if (g_relFrame < STAGE3_PRIEST_RALLY_END) {
            int pSN = -1, px = 0, py = 0;
            double pdr = 0.0, pur = 0.0;
            findPriest(info, pSN, px, py, pdr, pur);
            if (pSN >= 0) stage2RallyByPriest(info, px, py);
        }
        stage3CombatOn(info);       //向动态目标D推进 + 交战分派
    }
    stage3RallyToSlot(info);        //落点流控:独立于闸门,攻塔链一活就生效
}
/* ---------- 阶段3集结网格 ---------- */
//第idx个落点的块坐标:锚点方形环由内向外取,环半径按STAGE3_SLOT_GAP递增;
//保证任一落点四正邻不被其它落点占据,避免内核判终点封闭;中心格跳过,留给集结锚点本身。
//只收已探明草地;idx取参与集结单位按SN升序的序号,同批单位每次占同一个格。
void UsrAI::slotPoint(int ax, int ay, int idx, int& outX, int& outY)
{
    int seq = 0;
    for (int r = 1; r <= STAGE3_SLOT_MAX_RING; r++) {
        int d = r * STAGE3_SLOT_GAP;
        for (int oy = -d; oy <= d; oy += STAGE3_SLOT_GAP) {
            for (int ox = -d; ox <= d; ox += STAGE3_SLOT_GAP) {
                int vx = (ox < 0) ? -ox : ox;
                int vy = (oy < 0) ? -oy : oy;
                if (vx != d && vy != d) continue;        //只取方形环
                int tx = ax + ox, ty = ay + oy;
                if (tx < 1 || tx > 98 || ty < 1 || ty > 98) continue;
                if (gameMap[tx][ty] != 0) continue;      //只收已探明草地
                if (seq == idx) { outX = tx; outY = ty; return; }
                seq++;
            }
        }
    }
    outX = ax; outY = ay;                                //兜底:环号用尽或全被过滤
}

//单侧屏护落点:环和间距都照 slotPoint 来,阵型密度完全一致,只多一道半平面筛选:
//基准方向取"祭司->最远角点"即 farCorner,切线过祭司且垂直于该方向,
//只保留朝向角点的那半环,即村民全部落在祭司与最远角点之间;该半环在方形环上呈V型,
//顶点指向角点,两臂伸向两侧;筛选后无可用格则回退原四向枚举。
void UsrAI::slotPointGuard(int ax, int ay, int idx, int& outX, int& outY,
                           int cornerX, int cornerY)
{
    int cdx = cornerX - ax, cdy = cornerY - ay;
    int seq = 0;
    for (int r = 1 + STAGE3_GUARD_SKIP_RING; r <= STAGE3_SLOT_MAX_RING; r++) {
        int d = r * STAGE3_SLOT_GAP;
        for (int oy = -d; oy <= d; oy += STAGE3_SLOT_GAP) {
            for (int ox = -d; ox <= d; ox += STAGE3_SLOT_GAP) {
                int vx = (ox < 0) ? -ox : ox;
                int vy = (oy < 0) ? -oy : oy;
                if (vx != d && vy != d) continue;        //只取方形环
                int tx = ax + ox, ty = ay + oy;
                if (tx < 1 || tx > 98 || ty < 1 || ty > 98) continue;
                if (gameMap[tx][ty] != 0) continue;      //只收已探明草地
                //投影定侧:落点偏移在"祭司->角点"方向上的分量为负则丢弃,只留角点那侧
                if (ox * cdx + oy * cdy < 0) continue;
                if (seq == idx) { outX = tx; outY = ty; return; }
                seq++;
            }
        }
    }
    slotPoint(ax, ay, idx, outX, outY);                  //兜底:半平面内无格,回退四向枚举
}

/* ---------- 阶段3集结完毕后的战略 ---------- */
//该点周围range格内的敌军数量,只数敌军队
int UsrAI::enemiesNear(const tagInfo& info, int bx, int by, double range)
{
    int n = 0;
    for (unsigned int i = 0; i < info.enemy_armies.size(); i++) {
        if (distanceBlock(bx, by, info.enemy_armies[i].BlockDR,
                          info.enemy_armies[i].BlockUR) <= range) n++;
    }
    return n;
}

//算目的地D:固定取最远角点附近首个可达地块,不再优先敌方武器工程厂。
//可达指gameMap标记为已探明草地,从角点向外螺旋扩展直到找到第一个可达格。
//扫不到可达格时退化用角点本身并返回true——这是必须的:
//未探索区域的gameMap是-1,而反攻本来就该往没去过的地方走,返回false会让全军永久停在原地。
bool UsrAI::computeStage3DestD(const tagInfo& info, int& dx, int& dy)
{
    int cx = 0, cy = 0;
    farCorner(cx, cy);
    const int CORNER_SCAN = 40;                 //自角点向外的方形环扫描上限,单位:格
    for (int r = 0; r < CORNER_SCAN; r++) {
        for (int ox = -r; ox <= r; ox++) {
            for (int oy = -r; oy <= r; oy++) {
                if (ox > -r && ox < r && oy > -r && oy < r) continue;   //只查当前环
                int tx = cx + ox, ty = cy + oy;
                if (tx < 1 || tx > 98 || ty < 1 || ty > 98) continue;
                if (gameMap[tx][ty] == 0) { dx = tx; dy = ty; return true; }
            }
        }
    }
    //探索还没铺到角点:直接拿角点当目的地,部队边走边把路探开,下一帧再收敛到可达格
    dx = cx;
    dy = cy;
    return true;
}

//推进,每帧调用:集结完成后全体向目的地D走,视野里一出现敌人或敌箭塔就交给交战分派。
//D 固定为最远角点附近首个可达地块(computeStage3DestD)。
//与旧突击者逻辑的区别:不再只推一个兵、不再只推一次——只要视野里没有敌情,
//全体非祭司单位每 STAGE3_ORDER_GAP 帧重下一次移动令,卡住或走偏都能自己纠正。
//"敌情"= 敌方军队 或 敌方箭塔:命中任一即停止推进、原地集火。
void UsrAI::stage3March(const tagInfo& info)
{
    //视野里有敌军就不推进,交给 stage3FightAll 打;打光了下一个 AI 帧自然恢复推进
    if (!info.enemy_armies.empty()) return;

    //视野里有敌方箭塔同样停下集火:敌箭塔射程7格与我方复合弓持平,
    //带着它继续走会被一路放箭。必须先把塔拔掉再推进。
    for (unsigned int i = 0; i < info.enemy_buildings.size(); i++) {
        if (info.enemy_buildings[i].Type != BUILDING_ARROWTOWER) continue;
        if (info.enemy_buildings[i].Percent < 100) continue;   //还没盖完的塔不算威胁
        return;
    }

    //取目的地D;算不出来(角点周围40格无可达地块)就不动
    if (!computeStage3DestD(info, s3DestX, s3DestY)) return;

    //首次真正发出推进令时打一条:用来分辨"推进到底有没有在跑"
    if (!s3MarchLogged) {
        s3MarchLogged = true;
        DebugText(QString("[推进] 帧%1 开始向D(%2,%3)推进 | 我方单位%4 敌军%5 敌建筑%6")
                  .arg(g_relFrame).arg(s3DestX).arg(s3DestY)
                  .arg((int)info.armies.size())
                  .arg((int)info.enemy_armies.size())
                  .arg((int)info.enemy_buildings.size()));
    }

    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        if (a.Sort == AT_PRIEST) continue;              //祭司由祭司逻辑单独指挥
        if (isS3Retreating(a.SN)) continue;             //正在后撤的不掺和,免得两条令打架
        if (a.NowState == HUMAN_STATE_ATTACKING) continue;   //正在开火的先让它打完
        if (distanceBlock(a.BlockDR, a.BlockUR, s3DestX, s3DestY) <= STAGE3_ARRIVE_TOL) continue;
        if (!canOrder(a.SN, STAGE3_ORDER_GAP)) continue;
        if (moveOrder(info, a.SN, detailOf(s3DestX), detailOf(s3DestY))) rememberOrder(a.SN);
    }
}

//交战分派,每帧调用:阶段3全体士兵集火离 townX/townY 最近的敌人;
//祭司另行指挥,同帧两条指令会被canOrder吞掉后一条;
//打敌方箭塔期间祭司转由priestAssaultTower接管。
//只在目标变化或本人空闲时才重下攻击令,否则内核suspendRelation会清掉已建立的关系。
void UsrAI::stage3FightAll(const tagInfo& info)
{
    int tx = 0, ty = 0;
    double tdr = 0.0, tur = 0.0;
    //参照点取市镇中心的细节坐标,候选敌人也用细节坐标,排序口径统一
    int nearestEnemySN = findNearestEnemy(info, detailOf(townX), detailOf(townY), 0.0,
                                          tx, ty, tdr, tur);
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        if (a.Sort == AT_PRIEST) continue;
        if (isS3Retreating(a.SN)) continue;   //正在后撤途中,退完再重新接敌

        int targetSN = nearestEnemySN;
        //无敌军时把敌方箭塔纳入候选,集火取距市镇中心最近的一座。
        //不限兵种:推进阶段遇到箭塔会整体停下,若只有复合弓兵能打塔,
        //随军的投石兵/方阵兵就会一直空转,所以这里对所有兵种开放。
        if (targetSN < 0) {
            double bestD = 1e18;
            for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
                if (info.enemy_buildings[j].Type != BUILDING_ARROWTOWER) continue;
                double d = distanceBlock(townX, townY,
                                         info.enemy_buildings[j].BlockDR + 1,
                                         info.enemy_buildings[j].BlockUR + 1);
                if (d < bestD) {
                    bestD = d;
                    targetSN = info.enemy_buildings[j].SN;
                }
            }
            //锁定敌箭塔后算定祭司转化落点并启动流控,只算一次
            if (targetSN >= 0 && !s3SlotLocked) {
                int px = 0, py = 0;
                for (unsigned int k = 0; k < info.armies.size(); k++) {
                    if (info.armies[k].Sort == AT_PRIEST) {
                        px = info.armies[k].BlockDR;
                        py = info.armies[k].BlockUR;
                        break;
                    }
                }
                for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
                    if (info.enemy_buildings[j].Type != BUILDING_SIEGE) continue;
                    int sdr = info.enemy_buildings[j].BlockDR;
                    int sur = info.enemy_buildings[j].BlockUR;
                    double bd = 1e18;
                    for (int ox = -1; ox <= 3; ox++) {
                        for (int oy = -1; oy <= 3; oy++) {
                            if (ox >= 0 && ox <= 2 && oy >= 0 && oy <= 2) continue;
                            int bx = sdr + ox, by = sur + oy;
                            if (bx < 1 || bx > 98 || by < 1 || by > 98) continue;
                            if (gameMap[bx][by] != 0) continue;
                            double dd = distanceBlock(px, py, bx, by);
                            if (dd < bd) { bd = dd; s3SlotX = bx; s3SlotY = by; }
                        }
                    }
                    break;
                }
                if (s3SlotX >= 0) {
                    s3SlotLocked = true;
                    s3RallyToSlot = true;
                }
            }
        }
        if (targetSN < 0) continue;

        map<int,int>::iterator at = s3AtkTarget.find(a.SN);
        bool changed = (at == s3AtkTarget.end()) || (at->second != targetSN);
        if (!changed && a.NowState != HUMAN_STATE_IDLE) continue;
        if (canOrder(a.SN, STAGE3_FIGHT_GAP)) {
            HumanAction(a.SN, targetSN);
            rememberOrder(a.SN);
            s3AtkTarget[a.SN] = targetSN;
        }
    }
}

//集结完毕后的战略入口:向目的地推进 + 交战分派
void UsrAI::stage3CombatOn(const tagInfo& info)
{
    stage3March(info);
    stage3FightAll(info);
}

//流控:攻塔链激活后全部村民不断在祭司周围按最密网格集结,复用阶段3网格
bool UsrAI::stage3RallyToSlot(const tagInfo& info)
{
    if (!s3RallyToSlot || s3SlotX < 0) return false;

    //中心取祭司实时块坐标:祭司走到哪村民跟到哪
    int priestSN = -1, px = 0, py = 0;
    double pdr = 0.0, pur = 0.0;
    findPriest(info, priestSN, px, py, pdr, pur);

    //单侧屏护:以祭司->最远角点为基准方向,村民只铺在这一侧,见 slotPointGuard
    int cornerBX = 0, cornerBY = 0;
    farCorner(cornerBX, cornerBY);

    //全部村民按SN升序编号,占祭司周围网格位,强行移动不停采集
    std::vector<int> ids;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        if (info.farmers[i].FarmerSort != 0) continue;
        ids.push_back(info.farmers[i].SN);
    }
    std::sort(ids.begin(), ids.end());
    double tolDetail = STAGE3_REGROUP_TOL * (double)CRASHBOX_SINGLEOB;
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.FarmerSort != 0) continue;
        int idx = (int)(std::lower_bound(ids.begin(), ids.end(), f.SN) - ids.begin());
        int tx = 0, ty = 0;
        slotPointGuard(px, py, idx, tx, ty, cornerBX, cornerBY);
        double tdr = detailOf(tx), tur = detailOf(ty);
        double ddx = f.DR - tdr, ddy = f.UR - tur;
        if (sqrt(ddx * ddx + ddy * ddy) <= tolDetail) continue;
        if (canOrder(f.SN, STAGE3_ORDER_GAP)) {
            if (moveOrder(info, f.SN, tdr, tur)) rememberOrder(f.SN);
        }
    }
    return false;
}

/* =====================================================================
 * 阶段3:弓兵近敌后撤
 * 被集火目标逼近 5 格内,朝市镇中心退 3 格,退完再重新接敌。
 * 只对复合弓兵生效,突击者与预备队不参与。
 * 后撤期间不下攻击令:内核的纯移动关系(CoreEven_JustMoveTo)只有 CoreDetail_Move,
 * 没有开火阶段,所以"退"和"打"在这一版内核里不能同时做,只能先退后打。
 * ===================================================================== */
//该弓兵是否正在后撤途中,是则本帧不参战
bool UsrAI::isS3Retreating(int sn)
{
    return (s3Retreating.count(sn) > 0);
}

//弓兵后撤:被集火目标逼近5格内就朝市镇中心退3格,退完解除,下帧重新接敌
void UsrAI::stage3Retreat(const tagInfo& info)
{
    if (gameStage != 3) { s3Retreating.clear(); return; }

    //开打闸门未开(人口还没到上限-1)时不动,避免和祭司周边集结抢指令
    if (!s3ArmyReady) { s3Retreating.clear(); return; }

    //1.先清理阵亡的,再把"已经走完"的解除:走完后内核会把单位转回 IDLE
    {
        std::set<int> alive;
        for (unsigned int i = 0; i < info.armies.size(); i++) alive.insert(info.armies[i].SN);
        for (std::set<int>::iterator it = s3Retreating.begin(); it != s3Retreating.end(); ) {
            if (alive.count(*it) == 0) s3Retreating.erase(it++); else ++it;
        }
        for (unsigned int i = 0; i < info.armies.size(); i++) {
            const tagArmy& a = info.armies[i];
            if (a.NowState != HUMAN_STATE_IDLE) continue;
            if (s3Retreating.count(a.SN) > 0) s3Retreating.erase(a.SN);
        }
    }

    //2.取本帧被集火的敌人(与 stage3FightAll 同一判据:离市镇中心最近的敌军)
    int tx = 0, ty = 0;
    double tdr = 0.0, tur = 0.0;
    int targetSN = findNearestEnemy(info, detailOf(townX), detailOf(townY), 0.0,
                                    tx, ty, tdr, tur);
    if (targetSN < 0) return;                 //本帧无敌军,不后撤

    //3.还没在退的复合弓兵:目标进了触发距离就朝市镇中心退 S3_RETREAT_STEP 格
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        if (a.Sort != AT_COMPOSITE_BOWMAN) continue;
        if (s3Retreating.count(a.SN) > 0) continue;     //已在退,别打断

        double ddx = a.DR - tdr, ddy = a.UR - tur;
        double L = blockLength();
        double dTarget = sqrt(ddx * ddx + ddy * ddy);
        if (dTarget >= S3_RETREAT_TRIGGER * L) continue;                  //还没逼近,照常打
        //离基地不足阈值就别再退了,否则一路退进市镇中心,等于放弃战场
        if (distanceBlock(a.BlockDR, a.BlockUR, townX, townY) < S3_RETREAT_NEAR_TOWN) continue;
        if (!canOrder(a.SN, S3_RETREAT_ORDER_GAP)) continue;

        //落点=自己沿"自己->市镇中心"方向平移 S3_RETREAT_STEP 格
        double tdx = detailOf(townX) - a.DR, tdy = detailOf(townY) - a.UR;
        double lenT = sqrt(tdx * tdx + tdy * tdy);
        if (lenT < 0.5) continue;                        //就在市镇中心上,无处可退
        double nrx = a.DR + tdx * (S3_RETREAT_STEP * L) / lenT;
        double nry = a.UR + tdy * (S3_RETREAT_STEP * L) / lenT;
        double hi = (double)MAP_L * L - 1.0;
        if (nrx < 1.0) nrx = 1.0; else if (nrx > hi) nrx = hi;
        if (nry < 1.0) nry = 1.0; else if (nry > hi) nry = hi;

        if (moveOrder(info, a.SN, nrx, nry)) {
            rememberOrder(a.SN);
            s3Retreating.insert(a.SN);
            DebugText(QString("[弓兵后撤] 帧%1 弓兵SN%2 目标SN%3 逼近至%4格,朝市镇中心退%5格")
                      .arg(g_relFrame).arg(a.SN).arg(targetSN)
                      .arg(dTarget / L, 0, 'f', 1)
                      .arg(S3_RETREAT_STEP));
        }
    }
}

// =====================================================================
// 祭司
// =====================================================================
/* ---------- 查询与安全点 ---------- */
//找祭司编号和位置
void UsrAI::findPriest(const tagInfo& info, int& sn, int& bx, int& by, double& dr, double& ur)
{
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        if (info.armies[i].Sort == AT_PRIEST) {
            sn = info.armies[i].SN;
            bx = info.armies[i].BlockDR;
            by = info.armies[i].BlockUR;
            dr = info.armies[i].DR;
            ur = info.armies[i].UR;
            return;
        }
    }
}

//祭司安全点,有箭塔躲箭塔旁,无则去市镇中心旁
bool UsrAI::findPriestSafeSpot(const tagInfo& info, int& x, int& y)
{
    int cx = 0, cy = 0;
    if (findTowerCenter(info, cx, cy)) {
        x = cx;
        y = cy;
        return true;
    }
    if (townX >= 0 && townY >= 0) {
        x = townX + 1;
        y = townY + 1;
        return true;
    }
    return false;
}
/* ---------- 开局探路 ---------- */
void UsrAI::priestExplore(const tagInfo& info)
{
    int priestSN = -1, priestX = 0, priestY = 0;
    double priestDR = 0.0, priestUR = 0.0;
    findPriest(info, priestSN, priestX, priestY, priestDR, priestUR);

    //四边中点坐标
    const int px[4] = {10, 50, 50, 90};
    const int py[4] = {50, 10, 90, 50};

    //首次:四边中点到市镇中心距离排序,算好3站目标,只做一次
    if (!priestExp.sorted) {
        double dist[4];
        int idx[4] = {0, 1, 2, 3};
        for (int i = 0; i < 4; i++)
            dist[i] = distanceBlock(townX, townY, px[i], py[i]);
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3 - i; j++)
                if (dist[idx[j]] > dist[idx[j + 1]]) {
                    int t = idx[j]; idx[j] = idx[j + 1]; idx[j + 1] = t;
                }
        int nearIdx = idx[0], second = idx[1];
        priestExp.tx[0] = px[second];   priestExp.ty[0] = py[second];            //1.第二近边中点
        priestExp.tx[1] = px[nearIdx];  priestExp.ty[1] = py[nearIdx];           //2.最近边中点
        priestExp.tx[2] = townX;        priestExp.ty[2] = townY;                 //3.市镇中心
        priestExp.sorted = true;
        priestExp.visitIndex = 0;
        priestExp.stillFrames = 0;
        priestExp.lastDR = priestDR;
        priestExp.lastUR = priestUR;
        //探针:三站算定,一次性打出全貌——市镇中心、四个候选边中点的距离与排名、
        //以及最终取到的三站坐标。用来核对"第1站到底该是哪个点、排序有没有反"。
        int rank[4] = {0, 0, 0, 0};
        for (int m = 0; m < 4; m++) rank[idx[m]] = m + 1;
        DebugText(QString("[祭司·探路] 帧%1 ==三站算定== 市镇中心(%2,%3) 祭司起始块(%4,%5)")
                  .arg(g_relFrame).arg(townX).arg(townY).arg(priestX).arg(priestY));
        for (int k = 0; k < 4; k++) {
            DebugText(QString("[祭司·探路]   候选%1: 边中点(%2,%3) 距中心%4格 排名%5%6")
                      .arg(k).arg(px[k]).arg(py[k])
                      .arg(dist[k], 0, 'f', 1).arg(rank[k])
                      .arg(k == nearIdx ? "  ← 取作最近" : (k == second ? "  ← 取作第二近" : "")));
        }
        DebugText(QString("[祭司·探路]   取定: 第1站=(%1,%2)[第二近] 第2站=(%3,%4)[最近] 第3站=(%5,%6)[市镇中心]")
                  .arg(priestExp.tx[0]).arg(priestExp.ty[0])
                  .arg(priestExp.tx[1]).arg(priestExp.ty[1])
                  .arg(priestExp.tx[2]).arg(priestExp.ty[2]));
    }

    //3站走完,停住等5600帧交接
    if (priestExp.visitIndex >= 3) return;

    //连续10帧不动判到达,立刻下令去下一站,不等canOrder冷却
    //同一局内帧只采样一次:内核一帧内可能多次唤醒 AI 线程,重复采样会把 10 帧判据
    //压缩成 1 帧,还没走到就判到站跳下一站,OJ 端点首站直接从第二近跳到最近。
    if (g_relFrame != priestExp.lastSampleFrame) {
        priestExp.lastSampleFrame = g_relFrame;
        double dx = priestDR - priestExp.lastDR;
        double dy = priestUR - priestExp.lastUR;
        if (dx * dx + dy * dy < 1.0) {
            priestExp.stillFrames++;
        } else {
            priestExp.stillFrames = 0;
            priestExp.lastDR = priestDR;
            priestExp.lastUR = priestUR;
        }
    }
    if (priestExp.stillFrames >= 10) {
        //探针:到站判定触发。把"停住"时的实际位置与离本站的距离打出来——
        //distanceBlock 就是"10帧不动即到站"这个判据里缺的那一项,
        //看这一栏就能判断每次推进到底是"真的走到了"还是"半路被挡误判"。
        double dHit = distanceBlock(priestX, priestY,
                                    priestExp.tx[priestExp.visitIndex],
                                    priestExp.ty[priestExp.visitIndex]);
        DebugText(QString("[祭司·探路] 帧%1 ★到站判定触发 本站%2/3 目标(%3,%4) | 当前块(%5,%6) 距本站%7格 | 停住累计%8帧 → 推进到第%9站")
                  .arg(g_relFrame).arg(priestExp.visitIndex + 1)
                  .arg(priestExp.tx[priestExp.visitIndex])
                  .arg(priestExp.ty[priestExp.visitIndex])
                  .arg(priestX).arg(priestY)
                  .arg(dHit, 0, 'f', 1)
                  .arg(priestExp.stillFrames)
                  .arg(priestExp.visitIndex + 2));
        priestExp.visitIndex++;
        priestExp.stillFrames = 0;
        if (priestExp.visitIndex >= 3) return;
        if (moveOrder(info, priestSN, detailOf(priestExp.tx[priestExp.visitIndex]), detailOf(priestExp.ty[priestExp.visitIndex]))) rememberOrder(priestSN);
        priestExp.lastDR = priestDR;
        priestExp.lastUR = priestUR;
        return;
    }

    //探针:探路行走状态,周期打点。看 visitIndex 会不会"跳站"、
    //stillFrames 有没有在涨(涨=被挡)、以及离本站的距离是否在缩小。
    if (priestExpProbeFrame < 0 || g_relFrame - priestExpProbeFrame >= FOOD_PROBE_INTERVAL) {
        priestExpProbeFrame = g_relFrame;
        DebugText(QString("[祭司·探路] 帧%1 走向第%2/3站 目标(%3,%4) | 当前块(%5,%6) 距本站%7格 | 停住计数%8 上次采样帧%9")
                  .arg(g_relFrame).arg(priestExp.visitIndex + 1)
                  .arg(priestExp.tx[priestExp.visitIndex])
                  .arg(priestExp.ty[priestExp.visitIndex])
                  .arg(priestX).arg(priestY)
                  .arg(distanceBlock(priestX, priestY,
                                     priestExp.tx[priestExp.visitIndex],
                                     priestExp.ty[priestExp.visitIndex]), 0, 'f', 1)
                  .arg(priestExp.stillFrames)
                  .arg(priestExp.lastSampleFrame));
    }

    //走向当前站,30帧重令,被引开或卡住自动纠正
    if (canOrder(priestSN, 30)) {
        if (moveOrder(info, priestSN, detailOf(priestExp.tx[priestExp.visitIndex]), detailOf(priestExp.ty[priestExp.visitIndex]))) rememberOrder(priestSN);
    }
}
/* ---------- 治疗与转化 ---------- */
//安全点附近给2格内受伤单位治疗,军队农民各一遍
void UsrAI::priestHealNearby(const tagInfo& info, int priestSN, int px, int py)
{
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        if (a.SN == priestSN) continue;
        if (a.Blood >= a.MaxBlood) continue;
        if (distanceBlock(px, py, a.BlockDR, a.BlockUR) <= 2.0
            && canOrder(priestSN, 25)) {
            HumanAction(priestSN, a.SN);
            rememberOrder(priestSN);
            break;
        }
    }
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.Blood >= f.MaxBlood) continue;
        if (distanceBlock(px, py, f.BlockDR, f.BlockUR) <= 2.0
            && canOrder(priestSN, 25)) {
            HumanAction(priestSN, f.SN);
            rememberOrder(priestSN);
            break;
        }
    }
}

//在range格内选生命值最高的敌方单位作转化目标,同血量取近;返回SN,无则-1
int UsrAI::findBestConvertTarget(const tagInfo& info, int priestX, int priestY,
                                 double range, int& outX, int& outY,
                                 double& outDR, double& outUR)
{
    int bestSN = -1;
    int bestBlood = -1;
    double bestDist = 99999999.0;
    //先遍历敌方军队,取生命值最高者
    for (unsigned int i = 0; i < info.enemy_armies.size(); i++) {
        const tagArmy& e = info.enemy_armies[i];
        if (e.Blood <= 0) continue;
        double d = distanceBlock(priestX, priestY, e.BlockDR, e.BlockUR);
        if (d > range) continue;
        if (e.Blood > bestBlood || (e.Blood == bestBlood && d < bestDist)) {
            bestBlood = e.Blood;
            bestDist = d;
            bestSN = e.SN;
            outX = e.BlockDR;
            outY = e.BlockUR;
            outDR = e.DR;
            outUR = e.UR;
        }
    }
    return bestSN;
}

/* ---------- 攻塔转化 ---------- */
//我方士兵开始攻击敌方箭塔后,祭司前往武器工程厂四周最近可达点并转化
//返回true表示本帧已接管祭司,调用方不再执行常规治疗转化退避
bool UsrAI::priestAssaultTower(const tagInfo& info)
{
    //1.未激活时探测触发:本帧是否有我方单位把某座敌方箭塔当作攻击对象
    if (!s3PriestTowerOn) {
        for (unsigned int i = 0; i < info.armies.size(); i++) {
            if (info.armies[i].Sort == AT_PRIEST) continue;
            if (info.armies[i].WorkObjectSN < 0) continue;
            for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
                if (info.enemy_buildings[j].Type != BUILDING_ARROWTOWER) continue;
                if (info.enemy_buildings[j].SN != info.armies[i].WorkObjectSN) continue;
                s3PriestTowerOn = true;  //锁存:读条3.2~9.6秒,中途换目标会把计时清零
                break;
            }
            if (s3PriestTowerOn) break;
        }
        if (!s3PriestTowerOn) return false;
    }

    int priestSN = -1, px = 0, py = 0;
    double pdr = 0.0, pur = 0.0;
    findPriest(info, priestSN, px, py, pdr, pur);

    //2.取武器工程厂SN
    int siegeSN = -1;
    for (unsigned int j = 0; j < info.enemy_buildings.size(); j++) {
        if (info.enemy_buildings[j].Type != BUILDING_SIEGE) continue;
        siegeSN = info.enemy_buildings[j].SN;
        break;
    }
    if (siegeSN < 0) return false;           //无攻城厂:交回常规逻辑

    //3.读触发源锁存的落点,未算定则本帧不动
    if (s3SlotX < 0) return true;
    int goalX = s3SlotX, goalY = s3SlotY;

    //4.未到转化距离则过去,够近直接转化
    //  65.586 是内核转化建筑的贴邻阈值:sideLength/2+2*CRASHBOX_SINGLEOB,武器工程厂地基 MIDDLE 时等于 3*35.777/2+2*5.96
    if (fabs(pdr - detailOf(goalX)) > 65.586 || fabs(pur - detailOf(goalY)) > 65.586) {
        if (canOrder(priestSN, 30)) {
            if (moveOrder(info, priestSN, detailOf(goalX), detailOf(goalY))) rememberOrder(priestSN);
        }
        return true;
    }
    //读条中静默等待:转化建筑时 NowState 被内核改写成 WORKING,只认 WorkObjectSN,它有关系就等于目标SN
    for (unsigned int i = 0; i < info.armies.size(); i++)
        if (info.armies[i].SN == priestSN && info.armies[i].WorkObjectSN == siegeSN) return true;
    if (canOrder(priestSN, 30)) {
        HumanAction(priestSN, siegeSN);
        rememberOrder(priestSN);
    }
    return true;
}

/* ---------- 主行为 ---------- */
//祭司行为:受威胁后撤,安全时治疗与转化
void UsrAI::priestBehavior(const tagInfo& info)
{
    //阶段3:我方士兵一旦开始打箭塔,本链优先接管,早于读条保护,否则转化中会被return掉
    if (gameStage == 3 && priestAssaultTower(info)) return;

    //阶段3反攻:攻塔链激活前祭司原地待命,不移动不后撤不治疗不转化
    if (gameStage == 3 && !s3PriestTowerOn) return;

    int priestSN = -1, priestX = 0, priestY = 0;
    double priestDR = 0.0, priestUR = 0.0;
    findPriest(info, priestSN, priestX, priestY, priestDR, priestUR);
    //取转换冷却与当前状态,冷却为0才可转换
    int convertCD = 0;
    int priestState = HUMAN_STATE_IDLE;
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        if (info.armies[i].SN == priestSN) {
            convertCD = info.armies[i].ConvertCooldown;
            priestState = info.armies[i].NowState;
            break;
        }
    }

    //敌人检测:弓兵未锁定或锁定祭司时后撤
    //读条中保持,不打断转化
    if (priestState == HUMAN_STATE_ATTACKING) return;

    //扫描12格内敌方近战与弓兵,按档位取威胁:锁定我的弓兵>锁定我的近战>未锁定的弓兵>未锁定的近战
    //档内取距祭司最近者;投石车等不计入,锁定别的己方单位的敌人不计入
    //★ 威胁判定必须比转化搜索半径(见下方 CONVERT_RANGE)更远,否则两者之间会出现"盲区":
    //  祭司在盲区里看不到威胁,却会主动朝敌人走过去转化,于是被反复拉回敌人身边、
    //  在后撤与转化之间无限抢占,最终原地挨打致死。原值 11.0 配 20.0 转化半径就是这个盲区。
    const double THREAT_RANGE = 12.0;
    int threatSN = -1;
    int threatTier = 99;
    double threatDist = 99999999.0;
    double threatDR = 0.0, threatUR = 0.0;
    int threatBX = 0, threatBY = 0;
    for (unsigned int i = 0; i < info.enemy_armies.size(); i++) {
        const tagArmy& e = info.enemy_armies[i];
        if (e.Blood <= 0) continue;
        //只认弓兵与近战兵,投石车等返回-1
        int cat = threatCategory(e.Sort);
        if (cat < 0) continue;
        bool lockedOnMe = (e.NowState == HUMAN_STATE_ATTACKING
                           && e.WorkObjectSN == priestSN);
        bool unlocked = (e.NowState != HUMAN_STATE_ATTACKING);
        //锁定别的己方单位的敌人不算威胁
        if (!lockedOnMe && !unlocked) continue;
        double d = distanceBlock(priestX, priestY, e.BlockDR, e.BlockUR);
        if (d > THREAT_RANGE) continue;
        //档位:锁定我的弓兵0 锁定我的近战1 未锁定的弓兵2 未锁定的近战3
        int tier = (lockedOnMe ? 0 : 2) + cat;
        if (tier < threatTier || (tier == threatTier && d < threatDist)) {
            threatTier = tier;
            threatDist = d;
            threatSN = e.SN;
            threatDR = e.DR;
            threatUR = e.UR;
            threatBX = e.BlockDR;
            threatBY = e.BlockUR;
        }
    }

    //有威胁时:有箭塔则在塔心5格圆盘内取与威胁最远的可达点,无箭塔则沿背离威胁方向退5格
    if (threatSN >= 0) {
        int tcx = 0, tcy = 0;
        bool hasTower = findTowerCenter(info, tcx, tcy);
        int backX = -1, backY = -1;
        if (hasTower) {
            //候选点取塔心为圆心半径5格的圆盘,一格一块,挑离威胁最远的可达点
            const int RETREAT_RADIUS = 5;
            double bestDist = -1.0;
            for (int ox = -RETREAT_RADIUS; ox <= RETREAT_RADIUS; ox++) {
                for (int oy = -RETREAT_RADIUS; oy <= RETREAT_RADIUS; oy++) {
                    if (ox * ox + oy * oy
                        > RETREAT_RADIUS * RETREAT_RADIUS) continue;
                    int cx = tcx + ox, cy = tcy + oy;
                    //可达=界内+已探明草地+无占格
                    if (!canBuildHere(info, cx, cy, 1)) continue;
                    double cd = distanceBlock(cx, cy, threatBX, threatBY);
                    if (cd > bestDist) {
                        bestDist = cd;
                        backX = cx;
                        backY = cy;
                    }
                }
            }
        }
        if (backX < 0) {
            //无箭塔或圆盘内无可达点:基准取塔心/祭司,参照取威胁,沿背离方向退RETREAT_STEP格
            double baseX = hasTower ? detailOf(tcx) : priestDR;
            double baseY = hasTower ? detailOf(tcy) : priestUR;
            double refX = hasTower ? detailOf(threatBX) : threatDR;
            double refY = hasTower ? detailOf(threatBY) : threatUR;
            double dx = baseX - refX;
            double dy = baseY - refY;
            double len = sqrt(dx * dx + dy * dy);
            if (len <= 0.001) { dx = 1.0; dy = 0.0; }
            else { dx /= len; dy /= len; }
            const double RETREAT_STEP = 5.0;
            double L = blockLength();
            backX = clampBlock((int)floor((baseX + dx * RETREAT_STEP * L) / L), 1, 98);
            backY = clampBlock((int)floor((baseY + dy * RETREAT_STEP * L) / L), 1, 98);
        }
        //探针:祭司血量低却不退时,看威胁判定与后撤落点各自的结果
        if (priestSN >= 0 && (priestProbeFrame < 0 || g_relFrame - priestProbeFrame >= FOOD_PROBE_INTERVAL)) {
            priestProbeFrame = g_relFrame;
            int pblood = -1, pmax = -1;
            for (unsigned int i = 0; i < info.armies.size(); i++) {
                if (info.armies[i].SN != priestSN) continue;
                pblood = info.armies[i].Blood; pmax = info.armies[i].MaxBlood; break;
            }
            DebugText(QString("[祭司·后撤] 帧%1 祭司SN%2 血%3/%4 块(%5,%6) | 威胁SN%7 档%8 距%9格 | 有塔%10 落点(%11,%12) | 可下令%13")
                      .arg(g_relFrame).arg(priestSN).arg(pblood).arg(pmax)
                      .arg(priestX).arg(priestY)
                      .arg(threatSN).arg(threatTier).arg(threatDist, 0, 'f', 1)
                      .arg(hasTower ? "是" : "否").arg(backX).arg(backY)
                      .arg(canOrder(priestSN, 30) ? "是" : "否"));
        }
        if (backX >= 0 && distanceBlock(priestX, priestY, backX, backY) > 1.0
            && canOrder(priestSN, 30)) {
            if (moveOrder(info, priestSN, detailOf(backX), detailOf(backY))) rememberOrder(priestSN);
        }
        return;
    }

    //无威胁时:冷却就绪则选10格内生命值最高的目标转化,直到转换成功
    if (convertCD == 0) {
        int tgtX = 0, tgtY = 0;
        double tgtDR = 0.0, tgtUR = 0.0;
        //★ 转化搜索半径 10 格 < 威胁判定 THREAT_RANGE 12 格,两者不留盲区:
        //  能看到的转化目标必定已被威胁判定覆盖,不会再出现"看不见威胁却朝它走"的情况。
        //  原值 20.0 比威胁半径 11.0 大,11~20 格区间成了盲区,祭司在那里反复横跳送死。
        //  10 格也仍在 DIS_PRIEST(=12)的转化距离内,选中的目标够得着。
        const double CONVERT_RANGE = 10.0;
        //10格内生命值最高;目标死亡后本函数下一帧自然选到下一个
        int tgtSN = findBestConvertTarget(info, priestX, priestY, CONVERT_RANGE,
                                          tgtX, tgtY, tgtDR, tgtUR);
        if (tgtSN >= 0) {
            double d = distanceBlock(priestX, priestY, tgtX, tgtY);
            if (d <= double(DIS_PRIEST)) {
                if (canOrder(priestSN, 30)) {
                    HumanAction(priestSN, tgtSN);
                    rememberOrder(priestSN);
                }
            } else if (canOrder(priestSN, 30)) {
                if (moveOrder(info, priestSN, tgtDR, tgtUR)) rememberOrder(priestSN);
            }
            return;
        }
    }

    //冷却中或无目标:治疗,之后回防到安全点
    priestHealNearby(info, priestSN, priestX, priestY);

    int towerX = 0, towerY = 0;
    if (findPriestSafeSpot(info, towerX, towerY)
        && distanceBlock(priestX, priestY, towerX, towerY) > 8.0
        && canOrder(priestSN, 40)) {
        if (moveOrder(info, priestSN, detailOf(towerX), detailOf(towerY))) rememberOrder(priestSN);
    }
}
// =====================================================================
// 框架:地图、阶段与主循环
// =====================================================================
/* ---------- 地图维护 ---------- */
//地图更新:0草地1海洋-1未探索
void UsrAI::updateMapInfo(const tagInfo& info)
{
    //首帧全量刷新,此后仅按内核给出的本帧新增探索格做增量刷新
    if (!mapRefreshed) {
        for (int i = 0; i < 100; i++) {
            for (int j = 0; j < 100; j++) {
                const tagTerrain& t = (*info.theMap)[i][j];
                if (t.type == MAPPATTERN_GRASS) {
                    gameMap[i][j] = 0;
                } else if (t.type == MAPPATTERN_OCEAN) {
                    gameMap[i][j] = 1;
                } else {
                    gameMap[i][j] = -1;
                }
            }
        }
        mapRefreshed = true;
        return;
    }
    for (unsigned int k = 0; k < info.exploredUpdate.size(); k++) {
        int i = info.exploredUpdate[k].x;
        int j = info.exploredUpdate[k].y;
        if (i < 0 || i >= 100 || j < 0 || j >= 100) continue;
        const tagTerrain& t = (*info.theMap)[i][j];
        if (t.type == MAPPATTERN_GRASS) {
            gameMap[i][j] = 0;
        } else if (t.type == MAPPATTERN_OCEAN) {
            gameMap[i][j] = 1;
        } else {
            gameMap[i][j] = -1;
        }
    }
}
/* ---------- 开局基准点 ---------- */
//抓开局房屋箭塔作选址基准
void UsrAI::captureBasePoints(const tagInfo& info)
{
    if (baseInfo.set) return;
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (baseInfo.homeX < 0 && info.buildings[i].Type == BUILDING_HOME
            && info.buildings[i].Percent >= 100) {
            baseInfo.homeX = info.buildings[i].BlockDR;
            baseInfo.homeY = info.buildings[i].BlockUR;
        }
        if (baseInfo.towerX < 0 && info.buildings[i].Type == BUILDING_ARROWTOWER
            && info.buildings[i].Percent >= 100) {
            baseInfo.towerX = info.buildings[i].BlockDR;
            baseInfo.towerY = info.buildings[i].BlockUR;
        }
    }
    baseInfo.set = true;
}
/* ---------- 阶段切换 ---------- */
//阶段推进:升铜器进阶段2,局内帧24000进阶段3
void UsrAI::updateStage(int relativeFrame, const tagInfo& info)
{
    if (gameStage == 1 && info.civilizationStage == CIVILIZATION_BRONZEAGE) {
        gameStage = 2;
    }
    if (gameStage == 2 && relativeFrame >= STAGE3_FRAME) {
        gameStage = 3;
    }
}
/* ---------- 主循环 ---------- */
// =====================================================================
// 调试输出:科技总览/村民工作状态/资源数量
// 这些都是 DebugText 输出,走队列不占内核每帧指令上限;由 strategyMain 末尾调用
// =====================================================================
/* ---------- 科技研究总览,每60秒 ---------- */
void UsrAI::reportTechStatus(const tagInfo& info)
{
    if (techReportFrame >= 0 && g_relFrame - techReportFrame < TECH_REPORT_INTERVAL) return;
    techReportFrame = g_relFrame;

    static const TechItem techTable[] = {
        {&UsrAI::hasCompositeTech,     BUILDING_RANGE,    BUILDING_RANGE_UPGRADE_COMPOSITE_BOW,   TCOST_COMPOSITE,     nullptr,           2},
        {&UsrAI::hasWoodTech,          BUILDING_MARKET,   BUILDING_MARKET_WOOD_UPGRADE,           TCOST_WOOD,          nullptr,           1},
        {&UsrAI::hasCraftTech,         BUILDING_MARKET,   BUILDING_MARKET_WOOD_UPGRADE,           TCOST_CRAFT,         &UsrAI::hasWoodTech,      2},
        {&UsrAI::hasFarmTech,          BUILDING_MARKET,   BUILDING_MARKET_FARM_UPGRADE,           TCOST_FARM,          nullptr,           2},
        {&UsrAI::hasPlowTech,          BUILDING_MARKET,   BUILDING_MARKET_FARM_UPGRADE,           TCOST_PLOW,          &UsrAI::hasFarmTech,      2},
        {&UsrAI::hasArcherDefTech,     BUILDING_STOCK,    BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER,  TCOST_ARCHER_DEF,    nullptr,           2},
        {&UsrAI::hasArcherScaleTech,   BUILDING_STOCK,    BUILDING_STOCK_UPGRADE_DEFENSE_ARCHER,  TCOST_ARCHER_SCALE,  &UsrAI::hasArcherDefTech, 2},
        {&UsrAI::hasGoldTech,          BUILDING_MARKET,   BUILDING_MARKET_GOLD_UPGRADE,           TCOST_GOLD,          nullptr,           2},
        {&UsrAI::hasLogistics,         BUILDING_ARMYCAMP, BUILDING_ARMYCAMP_RESEARCH_LOGISTICS,   TCOST_LOGISTICS,     nullptr,           2},
        {&UsrAI::hasWheelTech,         BUILDING_MARKET,   BUILDING_MARKET_WHEEL_UPGRADE,        TCOST_WHEEL,         nullptr,           2},
    };
    static const int N = (int)(sizeof(techTable) / sizeof(techTable[0]));

    int done = 0;
    for (int i = 0; i < N; i++) if (this->*(techTable[i].flag)) done++;
    DebugText(QString("[科技总览] 帧%1 阶段%2 已研%3/%4 | 食%5 木%6 金%7")
              .arg(g_relFrame).arg(gameStage).arg(done).arg(N)
              .arg(info.Meat).arg(info.Wood).arg(info.Gold));
    for (int i = 0; i < N; i++) {
        const TechItem& t = techTable[i];
        QString tn;
        int tl = 0;
        techNameOf(t, tn, tl);
        const char* st;
        if (this->*(t.flag))                 st = "已研";
        else if (techInProgress[i])          st = "在研中";
        else if (t.preFlag && !(this->*(t.preFlag))) st = "前置未满足";
        else if (gameStage < t.minStage)      st = "阶段未到";
        else                                  st = "待研";
        int f = 0, w = 0, g = 0;
        techCost(t, f, w, g);
        DebugText(QString("  %1.%2 %3(%4级) [%5] 需%6 成本 食%7 木%8 金%9")
                  .arg(i + 1).arg(tn).arg(tn).arg(tl).arg(QString::fromUtf8(st))
                  .arg(techBuildNameOf(t.buildType)).arg(f).arg(w).arg(g));
    }
}

/* ---------- 村民工作状态,每15秒 ---------- */
void UsrAI::reportVillagers(const tagInfo& info)
{
    if (villagerReportFrame >= 0 && g_relFrame - villagerReportFrame < VILLAGER_REPORT_INTERVAL) return;
    villagerReportFrame = g_relFrame;

    DebugText(QString("[村民状态] 帧%1 共%2人").arg(g_relFrame).arg((int)info.farmers.size()));
    for (unsigned int i = 0; i < info.farmers.size(); i++) {
        const tagFarmer& f = info.farmers[i];
        if (f.FarmerSort != 0) continue;
        QString tag;
        std::map<int,int>::iterator nit = econ.newIndex.find(f.SN);
        if (econ.initialSN.count(f.SN) > 0) tag = QString("S%1").arg(nit == econ.newIndex.end() ? -1 : nit->second);
        else tag = QString("%1").arg(nit == econ.newIndex.end() ? -1 : nit->second);
        QString work = "无";
        std::map<int,int>::iterator wit = villagerWork.find(f.SN);
        if (wit != villagerWork.end()) {
            switch (wit->second) {
            case WORK_BERRY:     work = "采浆果"; break;
            case WORK_WOOD:      work = "砍树";   break;
            case WORK_GOLD:      work = "挖金矿"; break;
            case WORK_FARM:      work = "种田";   break;
            case WORK_BUILD:     work = "建造";   break;
            case WORK_DEER:      work = "采鹿尸"; break;
            case WORK_FARMBUILD: work = "建农田"; break;
            default:             work = "无";     break;
            }
        }
        QString state;
        switch (f.NowState) {
        case HUMAN_STATE_IDLE:     state = "闲置";   break;
        case HUMAN_STATE_WALKING:  state = "移动中"; break;
        case HUMAN_STATE_WORKING:  state = "工作中"; break;
        case HUMAN_STATE_ATTACKING:state = "战斗中"; break;
        default:                   state = "未知";   break;
        }
        DebugText(QString("  村民#%1 (SN=%2) 工种:%3 状态:%4").arg(tag).arg(f.SN).arg(work).arg(state));
    }
}

/* ---------- 当前资源数量,每15秒 ---------- */
void UsrAI::reportResource(const tagInfo& info)
{
    if (resReportFrame >= 0 && g_relFrame - resReportFrame < RESOURCE_REPORT_INTERVAL) return;
    resReportFrame = g_relFrame;

    DebugText(QString("[资源] 帧%1 食%2 木%3 金%4 石%5 | 人口%6/%7")
              .arg(g_relFrame).arg(info.Meat).arg(info.Wood).arg(info.Gold).arg(info.Stone)
              .arg(info.Human_Num).arg(info.Human_MaxNum));
}

/* ---------- 祭司位置与士兵数量,每30秒 ---------- */
//兵种名照 AT_ARMY 写,省掉 Army.h 依赖,日志好读
static const char* armySortName(int sort)
{
    switch (sort) {
    case AT_CLUBMAN:          return "棍棒兵";
    case AT_SLINGER:          return "投石兵";
    case AT_BOWMAN:           return "弓箭手";
    case AT_SCOUT:            return "侦察骑兵";
    case AT_SWORDSMAN:        return "战斧兵";
    case AT_IMPROVED:         return "改进型";
    case AT_CAVALRY:          return "骑兵";
    case AT_SHIP:             return "战船";
    case AT_STONE_THROWER:    return "投石车";
    case AT_PRIEST:           return "祭司";
    case AT_HOPLITE:          return "方阵兵";
    case AT_CHARIOT:          return "战车";
    case AT_CHARIOT_ARCHER:   return "战车弓兵";
    case AT_BROADSWORDSMAN:   return "阔剑兵";
    case AT_COMPOSITE_BOWMAN: return "复合弓兵";
    default:                  return "未知兵种";
    }
}

void UsrAI::reportUnits(const tagInfo& info)
{
    if (unitReportFrame >= 0 && g_relFrame - unitReportFrame < UNIT_REPORT_INTERVAL) return;
    unitReportFrame = g_relFrame;

    //祭司:SN、块坐标、细节坐标、血量;已阵亡则标"无"
    int psn = -1, pbx = 0, pby = 0;
    double pdr = 0.0, pur = 0.0;
    findPriest(info, psn, pbx, pby, pdr, pur);
    QString priestInfo;
    if (psn >= 0) {
        int pblood = -1, pmax = -1;
        for (unsigned int i = 0; i < info.armies.size(); i++) {
            if (info.armies[i].SN == psn) {
                pblood = info.armies[i].Blood;
                pmax = info.armies[i].MaxBlood;
                break;
            }
        }
        priestInfo = QString("SN=%1 块(%2,%3) 细节(%4,%5) 血量%6/%7")
                     .arg(psn).arg(pbx).arg(pby)
                     .arg(pdr, 0, 'f', 1).arg(pur, 0, 'f', 1)
                     .arg(pblood).arg(pmax);
    } else {
        priestInfo = "无(已阵亡或不可见)";
    }

    //士兵:按兵种计数,祭司单独列出
    int cntPriest = 0, cntArmy = 0;
    std::map<int,int> bySort;
    for (unsigned int i = 0; i < info.armies.size(); i++) {
        const tagArmy& a = info.armies[i];
        if (a.Sort == AT_PRIEST) { cntPriest++; continue; }
        cntArmy++;
        bySort[a.Sort]++;
    }
    QString armyDetail;
    for (std::map<int,int>::iterator it = bySort.begin(); it != bySort.end(); ++it) {
        armyDetail += QString("%1x%2 ").arg(QString::fromUtf8(armySortName(it->first)))
                                       .arg(it->second);
    }

    //造兵闸门探针:makeArmy 的上限判据用 info.armies.size(),该值把祭司与被转化来的
    //敌方单位都算进去,两端兵力构成一不同,同一判据结论就跟着变。
    int wantArmy = WANT_ARMY_W1;
    if (g_relFrame >= ARMY_W2_FRAME) wantArmy = WANT_ARMY_W2;
    if (g_relFrame >= ARMY_W3_FRAME) wantArmy = WANT_ARMY_W3;
    bool gateBlocked = ((int)info.armies.size() >= wantArmy) || (g_relFrame >= STAGE3_FRAME);
    QString gate = QString("阶段%1 armies%2/%3 %4 复合弓科技%5 投石%6")
                   .arg(gameStage).arg((int)info.armies.size()).arg(wantArmy)
                   .arg(gateBlocked ? "闸门关" : "闸门开")
                   .arg(hasCompositeTech ? "有" : "无")
                   .arg(countArmy(info, AT_SLINGER));

    //阶段3闸门探针:一眼看出锁在哪一环
    // 开打=s3ArmyReady,祭集=还在祭司周边集结期,敌塔=有几座已建成的敌箭塔在挡路
    {
        int eTower = 0;
        for (unsigned int i = 0; i < info.enemy_buildings.size(); i++) {
            if (info.enemy_buildings[i].Type != BUILDING_ARROWTOWER) continue;
            if (info.enemy_buildings[i].Percent < 100) continue;
            eTower++;
        }
        int destX = -1, destY = -1;
        bool destOK = computeStage3DestD(info, destX, destY);
        DebugText(QString("[闸门] 帧%1 阶段%2 开打%3 祭集%4 | D%5 敌军%6 敌建筑%7 敌塔%8 我方%9")
                  .arg(g_relFrame).arg(gameStage)
                  .arg(s3ArmyReady ? "是" : "否")
                  .arg(g_relFrame < STAGE3_PRIEST_RALLY_END ? "是" : "否")
                  .arg(destOK ? QString("(%1,%2)").arg(destX).arg(destY) : QString("算不出"))
                  .arg((int)info.enemy_armies.size())
                  .arg((int)info.enemy_buildings.size())
                  .arg(eTower)
                  .arg((int)info.armies.size()));
    }

    DebugText(QString("[单位] 帧%1 祭司:%2 | 士兵%3 祭司%4 总单位%5 | 兵种:%6")
              .arg(g_relFrame).arg(priestInfo).arg(cntArmy).arg(cntPriest)
              .arg((int)info.armies.size())
              .arg(armyDetail.isEmpty() ? QString("无") : armyDetail));
    DebugText(QString("[造兵] 帧%1 %2 | 人口%3/%4 食%5 金%6 石%7")
              .arg(g_relFrame).arg(gate)
              .arg(info.Human_Num).arg(info.Human_MaxNum)
              .arg(info.Meat).arg(info.Gold).arg(info.Stone));
    //科技闸门探针:靶场的复合弓、市场的工艺,实时成本与够不够钱,直接看哪项卡住
    {
        int cf = BUILDING_RANGE_UPGRADE_COMPOSITE_BOW_FOOD;
        int cw = BUILDING_RANGE_UPGRADE_COMPOSITE_BOW_WOOD;
        bool afford = (info.Meat >= cf && info.Wood >= cw);
        bool saving = (!afford && info.Meat * 2 >= cf && info.Wood * 2 >= cw);
        DebugText(QString("[科技闸门] 帧%1 复合弓需 食%2 木%3 %4 | 工艺需 食%5 木%6 %7")
                  .arg(g_relFrame).arg(cf).arg(cw)
                  .arg(info.Meat >= cf && info.Wood >= cw ? "够"
                       : (saving ? "攒中(让路)" : "不够"))
                  .arg(BUILDING_MARKET_CRAFT_UPGRADE_FOOD)
                  .arg(BUILDING_MARKET_CRAFT_UPGRADE_WOOD)
                  .arg(info.Meat >= BUILDING_MARKET_CRAFT_UPGRADE_FOOD
                       && info.Wood >= BUILDING_MARKET_CRAFT_UPGRADE_WOOD ? "够" : "不够"));
    }
}

void UsrAI::strategyMain(const tagInfo& info)
{
    //定位市镇中心
    int newTownX = -1, newTownY = -1;
    for (unsigned int i = 0; i < info.buildings.size(); i++) {
        if (info.buildings[i].Type == BUILDING_CENTER) {
            newTownX = info.buildings[i].BlockDR;
            newTownY = info.buildings[i].BlockUR;
            break;
        }
    }
    if (newTownX < 0) return;
    townX = newTownX;
    townY = newTownY;

    captureBasePoints(info);        //抓开局房屋箭塔基准
    if (gameStartFrame < 0) {
        //内核每局重建 UsrAI 实例,跨帧状态都是成员,构造即回到初值,
        //不用手动复位阶段状态,只记本局首帧绝对帧当换算基准。
        gameStartFrame = info.GameFrame;   //首帧记一次,之后都用局内帧
    }
    g_relFrame = info.GameFrame - gameStartFrame;   //刷新本帧局内帧

    updateMapInfo(info);

    //祭司:5600帧前探路,之后保护
    if (g_relFrame < PRIEST_EXPLORE_END_FRAME) {
        priestExplore(info);
    } else {
        priestBehavior(info);
    }

    updateStage(g_relFrame, info);

    // ---------- 生产与科技 ----------
    makeVillager(info);
    upgradeAge(info);
    if (gameStage == 3) ensureKeyBuildings(info);  //阶段3补建关键建筑
    makeArmy(info);
    researchTech(info);

    // ---------- 经济与建造 ----------
    //攻塔链的落点流控一激活,经济全停:采集、猎鹿、金矿、农田、建房、建造链都让位
    //新增经济函数只需放进本块即自动受闸
    if (!s3RallyToSlot) {
        earlyEcon(info);            //开局分工+村民登记+采集维护+金矿工+猎鹿
        maintainHouseBuilders(info); //抽调2名伐木工专职建房
        //建造链工人BUILDER_DONE后,若2人建房任务已完成且房屋被摧毁到<12,重新激活补房
        if (builder.phase == BUILDER_DONE && houseBuildersDone
            && countBuilding(info, BUILDING_HOME) < WANT_HOUSE_BRONZE) {
            builder.phase = BUILDER_HOUSE;
            builder.buildX = builder.buildY = -1;
            builder.orderFrame = -1;
        }
        buildHouse(info);           //第一任建造工盖房
        maintainFarmBuild(info);    //农田建造
        maintainFarmWork(info);     //农田维护
        builderChain(info);        //第二任建造工走建造链
    }

    // ---------- 军队与箭塔作战 ----------
    armyFight(info);
    towerFight(info);

    // ---------- 调试输出,全局,不受阶段3让位闸约束 ----------
    reportTechStatus(info);
    reportVillagers(info);
    reportResource(info);
    reportUnits(info);          //祭司位置与士兵数量,每30秒
}
/* ---------- 入口 ---------- */
void UsrAI::processData()
{
    tagInfo info = getInfo();
    strategyMain(info);
}
