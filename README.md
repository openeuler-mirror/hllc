# HLLC介绍

本文档介绍 HLLC（Hyper-Lowlatency-Communication），提供 HLLC 的基本概念与核心功能介绍，提供学习文档入口。

## 最新消息

- [2026-12-30]：新增支持配置文件可选，离散端口配置，支持dump功能和新增支持fork接口。
- [2026-09-30]：首次发布，HLLC 支持 TCP 和 UDP 两种场景socket劫持。

## 项目介绍

HLLC（Hyper-Lowlatency-Communication）是一款面向证券行情分发、交易请求等场景的低时延通信库。它利用共享内存加速同一主机上的进程间通信和鲲鹏超节点内的跨节点通信。

HLLC 支持 IPv4 TCP、UDP 单播和组播。使用标准 Socket 接口的动态链接应用可通过 HLLC 启动脚本接入，沿用已有的通信接口。

### 核心模块

| 模块 | 主要功能 |
| -- | -- |
| [Socket 适配（MPA）](src/mpa/) | 适配 TCP、UDP 接口，处理连接和事件通知。 |
| [数据传输（UBR）](src/ubr/) | 管理通信链路，负责数据收发和流量控制。 |
| [共享内存（SHM）](src/shm/) | 管理本机和跨节点共享内存。 |
| [基础设施](src/infra/) | 提供配置管理、日志、定时器和运行统计。 |
| [测试与诊断工具](util/) | 提供通信功能、性能和连通性测试。 |

### 对外核心接口函数

连接管理、数据收发和事件复用等接口请参见《[API 参考](docs/zh/api_reference.md)》。

## 目录结构

```text
hllc/
├── docs/                                                           # 项目文档
├── zh
       ├── api_reference.md                                         // API参考
       ├── configuration_description.md                             // 配置说明书
       ├── installation_guide.md                                    // 安装指南
       ├── quick_start.md                                           // 快速入门
       ├── faq.md                                                   // 常见问题
       └── release_notes.md                                         // 版本说明书   
├── include/          # 对外头文件
├── src/              # 通信库源码
├── util/             # 测试与诊断工具
├── test/             # 单元测试
├── third_party/      # 第三方依赖
├── package/          # 打包脚本
├── conf/             # 应用启动脚本
├── config.json       # 配置样例
├── build.sh          # 构建入口
├── CMakeLists.txt    # CMake 构建配置
└──README.md          # 项目介绍
```

## 版本说明书

版本特性和软硬件配套信息请参见《[版本说明书](docs/zh/release_notes.md)》。

## 环境部署

环境要求、编译和安装步骤请参见《[安装指南](docs/zh/installation_guide.md)》。运行参数请参见《[配置说明书](./docs/zh/configuration_description.md)》。

## 快速入门

应用接入和通信测试示例请参见《[快速入门](docs/zh/quick_start.md)》。

## 学习文档

| 学习文档名称 | 学习文档简介 |
| -- | -- |
| 《[版本说明书](docs/zh/release_notes.md)》 | 版本变更及软硬件配套信息。 |
| 《[安装指南](docs/zh/installation_guide.md)》 | 环境准备、编译安装和常见问题。 |
| 《[快速入门](docs/zh/quick_start.md)》 | 应用启动及 TCP、UDP 测试示例。 |
| 《[配置说明书](./docs/zh/configuration_description.md)》 | 配置项说明、取值范围和使用建议。 |
| 《[API 参考](docs/zh/api_reference.md)》 | 接口原型、参数和返回值。 |
| 《[常见问题](./docs/zh/faq.md)》 | 使用 HLLC 过程中的常见问题及解决方法。 |

## 免责声明

请在实际部署环境中验证应用的兼容性和性能。日志和报文记录可能包含敏感信息，请妥善保管并在分享前脱敏。

## License

HLLC 源代码采用木兰宽松许可证第 2 版（Mulan PSL v2），详见 [LICENSE](LICENSE)。

本仓库的文档采用知识共享署名 4.0 国际许可协议（CC BY 4.0），详见 [docs/LICENSE](docs/LICENSE)。

## 贡献声明

欢迎通过 Issue 或 Pull Request 反馈问题、改进代码、补充测试和完善文档。

## 致谢

感谢 openEuler 灵衢社区以及参与 HLLC 开发、测试和文档维护的贡献者。
