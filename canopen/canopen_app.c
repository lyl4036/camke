#include "canopen_app.h"
#include "CANopen.h"





// 应用需要的是状态的可观测性，而不是状态机的控制权：

// 状态查询：GetNmtState(nodeId) 让应用知道当前节点处于哪个状态。主站应用据此判断“从站是否已完成配置、可以发 Start 命令了”。

// 状态变化回调：OnNmtStateChanged(nodeId, newState) 在迁移发生时通知应用。例如从站进入 Operational 后，应用才允许发布过程数据。

// 这两个接口暴露的是状态快照和变迁事件，不是状态机的转换函数表。应用看到的是“当前是什么状态”“状态变了”，而不是“我来驱动状态机从 A 到 B”



//GetNmtState 这种直接返回协议状态枚举的接口，确实不是好的封装——它把 CANopen NMT 知识泄漏给了应用。正确的做法是暴露业务就绪度查询
struct canopen_app_t
{
    /* data */
    IsReadyForProcessData
    IsReadyForCfg()
    get——
    
    
    request_
    void *canopenStack;
};


canopen_app_handle_t canopen_app_init()
{

    
}

read_nodecfg_blocking(canopen_app_handle_t t,uint8_t *buff,uint32_t size,uint32_t timout )
write_nodecfg_blocking
RequestPreOperational(canopen_app_handle_t *t,)

is_


typedef enum {
    CANOPEN_RESULT_OK = 0,       /* 成功 */
    CANOPEN_RESULT_ERROR,        /* 通用错误 */
    CANOPEN_RESULT_TIMEOUT,      /* 超时 */
    CANOPEN_RESULT_INVALID_PARAM /* 参数无效 */
} canopen_result_t; 


















梳理方法：从业务场景反推接口
先列出上层应用在 CANopen 网络中真正需要完成的动作，再为每个动作设计一个业务语义接口。协议栈内部用哪个服务（NMT/PDO/SDO）去实现，对上层透明。

第一步：识别业务角色
先明确当前设备是 NMT 主站还是 NMT 从站。主站需要主动控制网络，从站只需响应。两者暴露的接口集合不同。

第二步：按业务能力分组
把上层动作归入几个稳定的能力域，每个域对应一组接口：

业务能力域	上层想做的事	接口语义示例	背后可能用到的协议服务
设备生命周期	启动/停止/复位某个节点	StartNode(id) / StopNode(id) / ResetNode(id)	NMT 命令
参数配置	读写远程节点的参数	ReadParam(id, index, sub, &val) / WriteParam(...)	SDO 上传/下载
实时数据发布	把一个信号值发到网络上	PublishSignal(signalId, value)	TPDO 映射与触发
实时数据订阅	接收并解码某个信号	SubscribeSignal(signalId, callback)	RPDO 接收与解码
健康监控	知道节点是否在线、是否故障	IsNodeAlive(id) / OnNodeFault(id, code)	心跳/节点守护 + EMCY
配置期声明	告诉栈“信号 A 走哪个 PDO、周期多少”	加载 EDS/DCF，或声明映射意图	PDO 映射配置（一次性）
关键判断：哪些接口该暴露，哪些该隐藏
必须暴露的：上层需要做决策或感知结果的能力。例如主站需要决定“何时启动从站”，所以 StartNode 必须暴露；应用需要知道“从站是否已可交换过程数据”，所以需要某种就绪通知。

应该隐藏的：协议栈内部自动执行的机制。例如从站收到 NMT 命令后自动切换状态、PDO 映射表在初始化时由配置工具生成、SDO 分段传输的重试逻辑——这些不需要上层干预。

需要谨慎暴露的：状态查询。直接返回 N
MTState
 枚举（Pre-Operational / Operational / Stopped）会把 CANopen 知识泄漏给上层。更好的做法是暴露业务就绪度：IsReadyForProcessData(id) 或回调 OnNodeReady(id)，语义是“可以发数据了”，而不是“当前处于 Operational”。

主站与从站的接口差异
主站需要主动控制能力：StartNode、StopNode、ResetNode、ConfigureNode、ScanNetwork。同时需要监控能力：IsNodeAlive、OnNodeStateChanged（以业务语义包装）。

从站通常不需要生命周期控制接口——状态切换由主站命令触发，协议栈自动响应。从站应用需要的是：发布自己的数据（PublishSignal）、响应收到的数据（SubscribeSignal）、上报故障（ReportFault）、感知自身状态变化（可选回调，用于决定是否允许某些本地操作）。

验证接口设计是否“封装到位”的检验标准
拿一个接口问：上层调用它时，是否需要知道任何 CANopen 协议概念？

StartNode(3)：不需要知道 NMT 命令码 0x01、COB-ID 0x000。通过。

GetNmtState(3)：需要知道 Operational/Pre-Operational 的含义。不通过，应改为 IsReadyForProcessData(3)。

PublishSignal(TEMP, 25.0)：不需要知道 TPDO 的 COB-ID、映射索引、传输类型。通过。

ConfigurePDO(1, 0x180, 0x1A00, ...)：需要知道 PDO 通信参数和映射参数的对象字典索引。不通过，应改为声明式配置（加载 EDS/DCF 或信号映射表）。

一个实用的组织方式
把接口按调用时机分两层：

初始化期（一次性声明）

加载设备描述（EDS/DCF）

声明信号到 PDO 的映射意图（“信号 A 走 TPDO1，周期 10ms”）

注册回调（OnNodeReady、OnFault、OnSignalReceived）

运行期（业务操作）

StartNode / StopNode

ReadParam / WriteParam

PublishSignal

IsNodeAlive

这样，上层代码里不会出现 NMT、PDO、SDO、COB-ID 这些词，只有“启动节点”“读写参数”“发布信号”“节点是否在线”这些业务语义。协议栈内部用什么服务去实现，是封装层的事。