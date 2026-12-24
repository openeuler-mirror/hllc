#!/bin/bash
# Copyright (c) 2026 Huawei Technologies Co., Ltd.
#
# HLC is licensed under Mulan PSL v2.
# You can use this software according to the terms and conditions of the Mulan PSL v2.
# You may obtain a copy of Mulan PSL v2 at:
#          http://license.coscl.org.cn/MulanPSL2
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
# EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
# MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
# See the Mulan PSL v2 for more details.
#------------------------------------------------------------------------------------
set -e

# 与构建时使用的版本号一致，默认 1.2.0
HLC_VERSION="${HLC_VERSION:-1.2.0}"

# 定义变量
RPM1="./output/ub-sim/release/BoostKit-HLC-${HLC_VERSION}-1.aarch64.rpm"
RPM2="./output/ub-sim/release/BoostKit-HLCperf-${HLC_VERSION}-1.aarch64.rpm"
LIB_PATH="/opt/hlc/lib"
SERVER_CORE=4
CLIENT_CORE=5
BUILD_SH="./build.sh"
SERVER_APP_CMD="taskset -c ${SERVER_CORE} /opt/hlc/bin/hlc /opt/hlc/bin/hlcperf tcp"
CLIENT_APP_CMD="taskset -c ${CLIENT_CORE} /opt/hlc/bin/hlc /opt/hlc/bin/hlcperf tcp"
TCP_SERVER="127.0.0.1:50010"
TCP_CLIENT="127.0.0.1:50015"
BLOCK_SIZE=240
IOPS=0
TIMES=10000
BLOCK_MODE="block"
OUTPUT_DIR="/opt/hlc/run"
CONFIG_FILE="/opt/hlc/conf/hlc_config.json"
RTT_OUTPUT_FILE="./rtt_info.txt"

# UDP 相关变量
UDP_SERVER_APP_CMD="taskset -c ${SERVER_CORE} /opt/hlc/bin/hlc /opt/hlc/bin/hlcperf udp"
UDP_CLIENT_APP_CMD="taskset -c ${CLIENT_CORE} /opt/hlc/bin/hlc /opt/hlc/bin/hlcperf udp"
UDP_SERVER_ADDR="127.0.0.1:50001"
UDP_CLIENT_ADDR="127.0.0.1:50000"
UDP_BLOCK_SIZE=240
UDP_IOPS=0
UDP_TIMES=20000

# 解析命令行参数
RUN_TCP=false
RUN_UDP=false

# 如果没有参数，默认运行所有测试
if [ $# -eq 0 ]; then
    RUN_TCP=true
    RUN_UDP=true
else
    for arg in "$@"; do
        case "$arg" in
            tcp)
                RUN_TCP=true
                ;;
            udp)
                RUN_UDP=true
                ;;
            *)
                echo "未知参数: $arg"
                echo "用法: $0 [tcp] [udp]"
                echo "如果没有参数，默认运行所有测试"
                exit 1
                ;;
        esac
    done
fi

echo "运行配置:"
echo "  TCP TEST: $RUN_TCP"
echo "  UDP TEST: $RUN_UDP"

sh "$BUILD_SH" release rpm

# 安装 RPM 包
echo "Installing RPM packages..."
rpm -ivh "$RPM1" --force
rpm -ivh "$RPM2" --force

# 修改配置文件，将 stat_printf_switch 改为 1
echo "Modifying configuration file..."
if [ -f "$CONFIG_FILE" ]; then
    # 备份原始配置文件
    cp "$CONFIG_FILE" "${CONFIG_FILE}.bak"
    # 修改 stat_printf_switch 为 1
    sed -i 's/"stat_printf_switch": *[0-9]/"stat_printf_switch": 1/' "$CONFIG_FILE"
    sed -i "s/\"latency_stat_num\": [0-9]\+/\"latency_stat_num\": $TIMES/g" "$CONFIG_FILE"
    echo "Configuration file updated: stat_printf_switch set to 1"
    # 修改 shm_type to 1 and shm_wr_delay_comp_switch 为 1
    sed -i 's/"shm_type": [0-9]*/"shm_type": 1/' "$CONFIG_FILE"
    sed -i 's/"shm_wr_delay_comp_switch": [0-9]*/"shm_wr_delay_comp_switch": 1/' "$CONFIG_FILE"
    echo "Configuration file updated: shm_type set to 1, shm_wr_delay_comp_switch set to 1"
else
    echo "Warning: Configuration file not found: $CONFIG_FILE"
fi

# 设置库路径
export LD_LIBRARY_PATH=$LIB_PATH:$LD_LIBRARY_PATH
echo "Updated LD_LIBRARY_PATH: $LD_LIBRARY_PATH"

# 检查 expect 是否安装
if ! command -v expect &> /dev/null; then
    echo "Error: expect is not installed. Please install it first."
    exit 1
fi

# 创建临时文件用于存储输出
SERVER_OUTPUT=$(mktemp)
CLIENT_OUTPUT=$(mktemp)
SERVER_PID_FILE=$(mktemp)
CLIENT_PID_FILE=$(mktemp)

# UDP 相关临时文件
UDP_SERVER_OUTPUT=$(mktemp)
UDP_CLIENT_OUTPUT=$(mktemp)
UDP_SERVER_PID_FILE=$(mktemp)
UDP_CLIENT_PID_FILE=$(mktemp)

# 清理函数
cleanup() {
    echo "Cleaning up..."

    # 测试后清理共享内存
    echo "Cleaning shared memory after test..."
    rm -rf /dev/shm/*

    # 恢复配置文件，将 stat_printf_switch 改回 0
    if [ -f "${CONFIG_FILE}.bak" ]; then
        cp "${CONFIG_FILE}.bak" "$CONFIG_FILE"
        echo "Configuration file restored: stat_printf_switch set to 0"
        rm -f "${CONFIG_FILE}.bak"
    fi

    rm -f "$SERVER_OUTPUT" "$CLIENT_OUTPUT" "$SERVER_PID_FILE" "$CLIENT_PID_FILE"
    rm -f "$UDP_SERVER_OUTPUT" "$UDP_CLIENT_OUTPUT" "$UDP_SERVER_PID_FILE" "$UDP_CLIENT_PID_FILE"
    pkill -f "/opt/hlc/bin/hlcperf" 2>/dev/null || true
}
trap cleanup EXIT

run_tcp_test() {
    # 测试前清理共享内存
    echo "Cleaning shared memory before Tcp test..."
    rm -rf /dev/shm/*

    # 启动服务器进程
    echo "Starting TCP server process..."
    expect << EOF > "$SERVER_OUTPUT" 2>&1 &
    set timeout 60
    log_user 1
    spawn $SERVER_APP_CMD

    expect {
        "HlcInit success." {
            send_user "Server initialized successfully\n"
            expect -re {Current PID=([0-9]+)}
            set server_pid \$expect_out(1,string)
            exec echo \$server_pid > $SERVER_PID_FILE
            send_user "Server PID: \$server_pid\n"
            expect "tcp>"
            
            # listen
            send "listen $TCP_SERVER\r"
            expect -re {Listen fd: ([0-9]+)}
            set listen_fd \$expect_out(1,string)
            send_user "Server listen FD: \$listen_fd\n"
            
            # accept
            send "accept \$listen_fd\r"
            expect -re {acceptFd=([0-9]+)}
            set accept_fd \$expect_out(1,string)
            send_user "Server accept FD: \$accept_fd\n"
            
            # rtts
            send "rtts \$accept_fd $BLOCK_SIZE $IOPS $TIMES $BLOCK_MODE\r"
            expect "Rtts success." {
                send_user "Server test completed successfully\n"
                # 关闭连接
                send "close \$listen_fd\r"
                send "close \$accept_fd\r"
                send "exit\r"
            } timeout {
                send_user "Timeout waiting for Rtts success\n"
                send "exit\r"
            }
        }
        timeout {
            send_user "Timeout waiting for server initialization\n"
            exit 1
        }
        eof {
            send_user "Server process exited unexpectedly\n"
            exit 1
        }
    }
    expect eof
EOF
    SERVER_EXPECT_PID=$!

    # 等待服务器启动
    echo "Waiting for server to start..."
    sleep 5

    # 检查服务器是否正在运行
    if ! ps -p $SERVER_EXPECT_PID > /dev/null; then
        echo "Error: Server expect process died"
        echo "Server output:"
        cat "$SERVER_OUTPUT"
        exit 1
    fi

    # 启动客户端进程
    echo "Starting TCP client process..."
    expect << EOF > "$CLIENT_OUTPUT" 2>&1
    set timeout 60
    log_user 1
    spawn $CLIENT_APP_CMD

    expect {
        "HlcInit success." {
            send_user "Client initialized successfully\n"
            expect -re {Current PID=([0-9]+)}
            set client_pid \$expect_out(1,string)
            exec echo \$client_pid > $CLIENT_PID_FILE
            send_user "Client PID: \$client_pid\n"
            expect "tcp>"

            # 添加 switchcheck off 指令
            send "switchcheck off\r"
            expect "Data Check switch is \"off\"." {
                send_user "Data check switch set successfully\n"
            } timeout {
                send_user "Timeout waiting for switchcheck response\n"
                exit 1
            }

            # connect
            send "connect $TCP_CLIENT $TCP_SERVER\r"
            expect -re {fd=([0-9]+)}
            set client_fd \$expect_out(1,string)
            send_user "Client FD: \$client_fd\n"
            
            # 等待服务器准备好
            sleep 10
            
            # rttc
            send "rttc \$client_fd $BLOCK_SIZE $IOPS $TIMES $BLOCK_MODE\r"
            sleep 10
            expect "Rttc success." {
                send_user "Client test completed successfully\n"
                # 关闭连接
                send "close \$client_fd\r"
                send "exit\r"
            } timeout {
                send_user "Timeout waiting for Rttc success\n"
                send "exit\r"
            }
        }
        timeout {
            send_user "Timeout waiting for client initialization\n"
            exit 1
        }
        eof {
            send_user "Client process exited unexpectedly\n"
            exit 1
        }
    }
    expect eof
EOF

    # 等待服务器进程结束
    echo "Waiting for server process to finish..."
    wait $SERVER_EXPECT_PID

    # 获取进程 PID
    SERVER_PID=$(cat "$SERVER_PID_FILE" 2>/dev/null || echo "")
    CLIENT_PID=$(cat "$CLIENT_PID_FILE" 2>/dev/null || echo "")

    echo "Server PID: $SERVER_PID"
    echo "Client PID: $CLIENT_PID"

    # 显示进程输出
    echo "Server output:"
    cat "$SERVER_OUTPUT"
    echo ""
    echo "Client output:"
    cat "$CLIENT_OUTPUT"
    echo ""

    # 收集并显示时延数据
    echo "Collecting latency data..."

    if [ -n "$CLIENT_PID" ]; then
        CLIENT_DELAY_FILE="$OUTPUT_DIR/delay_info_$CLIENT_PID.txt"
        if [ -f "$CLIENT_DELAY_FILE" ]; then
            # 清空输出文件并写入新的内容，同时显示在终端
            echo "Tcp latency data:" | tee -a "$RTT_OUTPUT_FILE"
            
            # 只提取包含 TCP_RTT_LATENCY 的行，同时追加到文件和显示在终端
            grep "TCP_RTT_LATENCY" "$CLIENT_DELAY_FILE" | tee -a "$RTT_OUTPUT_FILE"
            
            echo "" | tee -a "$RTT_OUTPUT_FILE"
            echo "Filtered TCP latency data has been written to $RTT_OUTPUT_FILE"
        else
            # 清空输出文件并写入警告信息，同时显示在终端
            echo "Warning: Client delay file not found: $CLIENT_DELAY_FILE" | tee "$RTT_OUTPUT_FILE"
        fi
    fi

    echo "Tcp test completed. Latency data saved to: $RTT_OUTPUT_FILE"
    echo ""
}

run_udp_test(){
    # 清理共享内存，为 UDP 测试做准备
    echo "Cleaning shared memory before UDP test..."
    rm -rf /dev/shm/*

    # 启动 UDP 服务器进程
    echo "Starting UDP server process..."
    expect << EOF > "$UDP_SERVER_OUTPUT" 2>&1 &
    set timeout 60
    log_user 1
    spawn $UDP_SERVER_APP_CMD

    expect {
        "HlcInit success." {
            send_user "UDP Server initialized successfully\n"
            expect -re {Current PID=([0-9]+)}
            set server_pid \$expect_out(1,string)
            exec echo \$server_pid > $UDP_SERVER_PID_FILE
            send_user "UDP Server PID: \$server_pid\n"
            expect "udp>"
            
            # bind
            send "bind $UDP_SERVER_ADDR\r"
            expect "Bind addr success." {
                send_user "UDP Server bind成功\n"
            } timeout {
                send_user "Timeout waiting for bind success\n"
                send "exit\r"
                exit 1
            }
            
            # rtts
            send "rtts $UDP_BLOCK_SIZE $UDP_IOPS $UDP_TIMES\r"
            expect "Rtts success." {
                send_user "UDP Server test completed successfully\n"
                # 关闭连接
                send "close\r"
                expect "Socket resource is closed. Please exit the cli"
                send "exit\r"
            } timeout {
                send_user "Timeout waiting for Rtts success\n"
                send "exit\r"
            }
        }
        timeout {
            send_user "Timeout waiting for UDP server initialization\n"
            exit 1
        }
        eof {
            send_user "UDP Server process exited unexpectedly\n"
            exit 1
        }
    }
    expect eof
EOF
    UDP_SERVER_EXPECT_PID=$!

    # 等待 UDP 服务器启动
    echo "Waiting for UDP server to start..."
    sleep 5

    # 检查 UDP 服务器是否正在运行
    if ! ps -p $UDP_SERVER_EXPECT_PID > /dev/null; then
        echo "Error: UDP Server expect process died"
        echo "UDP Server output:"
        cat "$UDP_SERVER_OUTPUT"
        exit 1
    fi

    # 启动 UDP 客户端进程
    echo "Starting UDP client process..."
    expect << EOF > "$UDP_CLIENT_OUTPUT" 2>&1
    set timeout 60
    log_user 1
    spawn $UDP_CLIENT_APP_CMD

    expect {
        "HlcInit success." {
            send_user "UDP Client initialized successfully\n"
            expect -re {Current PID=([0-9]+)}
            set client_pid \$expect_out(1,string)
            exec echo \$client_pid > $UDP_CLIENT_PID_FILE
            send_user "UDP Client PID: \$client_pid\n"
            expect "udp>"
            
            # bind
            send "bind $UDP_CLIENT_ADDR\r"
            expect "Bind addr success." {
                send_user "UDP Client bind成功\n"
            } timeout {
                send_user "Timeout waiting for bind success\n"
                send "exit\r"
                exit 1
            }
            
            # rttc
            send "rttc $UDP_SERVER_ADDR $UDP_BLOCK_SIZE $UDP_IOPS $UDP_TIMES\r"
            expect "Rttc success." {
                sleep 10
                send_user "UDP Client test completed successfully\n"
                # 关闭连接
                send "close\r"
                expect "Socket resource is closed. Please exit the cli"
                send "exit\r"
            } timeout {
                send_user "Timeout waiting for Rttc success\n"
                send "exit\r"
            }
        }
        timeout {
            send_user "Timeout waiting for UDP client initialization\n"
            exit 1
        }
        eof {
            send_user "UDP Client process exited unexpectedly\n"
            exit 1
        }
    }
    expect eof
EOF

    # 等待 UDP 服务器进程结束
    echo "Waiting for UDP server process to finish..."
    wait $UDP_SERVER_EXPECT_PID

    # 获取 UDP 进程 PID
    UDP_SERVER_PID=$(cat "$UDP_SERVER_PID_FILE" 2>/dev/null || echo "")
    UDP_CLIENT_PID=$(cat "$UDP_CLIENT_PID_FILE" 2>/dev/null || echo "")

    echo "UDP Server PID: $UDP_SERVER_PID"
    echo "UDP Client PID: $UDP_CLIENT_PID"

    # 显示 UDP 进程输出
    echo "UDP Server output:"
    cat "$UDP_SERVER_OUTPUT"
    echo ""
    echo "UDP Client output:"
    cat "$UDP_CLIENT_OUTPUT"
    echo ""

    # 收集并显示 UDP 时延数据
    echo "Collecting UDP latency data..."

    if [ -n "$UDP_CLIENT_PID" ]; then
        UDP_CLIENT_DELAY_FILE="$OUTPUT_DIR/delay_info_$UDP_CLIENT_PID.txt"
        if [ -f "$UDP_CLIENT_DELAY_FILE" ]; then
            # 将 UDP 时延信息追加到输出文件
            echo "" | tee -a "$RTT_OUTPUT_FILE"
            echo "UDP latency data:" | tee -a "$RTT_OUTPUT_FILE"
            
            # 提取 UDP 时延信息
            grep "UDP_RTT_LATENCY" "$UDP_CLIENT_DELAY_FILE" | tee -a "$RTT_OUTPUT_FILE"
            
            echo "" | tee -a "$RTT_OUTPUT_FILE"
            echo "Filtered UDP latency data has been added to $RTT_OUTPUT_FILE"
        else
            echo "Warning: UDP Client delay file not found: $UDP_CLIENT_DELAY_FILE" | tee -a "$RTT_OUTPUT_FILE"
        fi
    fi

    echo "Udp test completed. Latency data saved to: $RTT_OUTPUT_FILE"
    echo ""
}

> "$RTT_OUTPUT_FILE"

# 根据参数运行相应的测试
if $RUN_TCP; then
    run_tcp_test
fi

if $RUN_UDP; then
    run_udp_test
fi

echo "All test completed. Latency data saved to: $RTT_OUTPUT_FILE"