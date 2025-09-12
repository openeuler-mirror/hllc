#!/bin/bash

# 设置错误处理
set -e

# 定义变量
LIB_PATH="./build/my_pkg_root/lib"
SERVER_CORE=100
CLIENT_CORE=101
SERVER_APP_CMD="taskset -c ${SERVER_CORE} ./build/my_pkg_root/bin/hlcperf tcp"
CLIENT_APP_CMD="taskset -c ${CLIENT_CORE} ./build/my_pkg_root/bin/hlcperf tcp"
TCP_SERVER="127.0.0.1:50010"
TCP_CLIENT="127.0.0.1:50015"
BLOCK_SIZE=240
IOPS=0
TIMES=10000
BLOCK_MODE="block"
OUTPUT_DIR="./hlc/run"
CONFIG_FILE="./conf/hlc_config.json"
RTT_OUTPUT_FILE="./tcp_rtt_info.txt"

# 修改配置文件，将 stat_printf_switch 改为 1
echo "Modifying configuration file..."
if [ -f "$CONFIG_FILE" ]; then
    # 备份原始配置文件
    cp "$CONFIG_FILE" "${CONFIG_FILE}.bak"
    # 修改 stat_printf_switch 为 1
    sed -i 's/"stat_printf_switch": *[0-9]/"stat_printf_switch": 1/' "$CONFIG_FILE"
    sed -i "s/\"latency_stat_num\": [0-9]\+/\"latency_stat_num\": $TIMES/g" "$CONFIG_FILE"
    echo "Configuration file updated: stat_printf_switch set to 1"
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

# 清理函数
cleanup() {
    echo "Cleaning up..."
    
    # 恢复配置文件，将 stat_printf_switch 改回 0
    if [ -f "${CONFIG_FILE}.bak" ]; then
        cp "${CONFIG_FILE}.bak" "$CONFIG_FILE"
        echo "Configuration file restored: stat_printf_switch set to 0"
        rm -f "${CONFIG_FILE}.bak"
    fi
    
    rm -f "$SERVER_OUTPUT" "$CLIENT_OUTPUT" "$SERVER_PID_FILE" "$CLIENT_PID_FILE"
    pkill -f "/opt/hlc/bin/hlc" 2>/dev/null || true
    pkill -f "/opt/hlc/bin/hlcperf" 2>/dev/null || true
}
trap cleanup EXIT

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
        echo "Tcp latency data:" | tee -a "$RTT_OUTPUT_FILE"
        cat "$CLIENT_DELAY_FILE" | tee -a "$RTT_OUTPUT_FILE"
        echo "" | tee -a "$RTT_OUTPUT_FILE"
    else
        echo "Warning: Client delay file not found: $CLIENT_DELAY_FILE" | tee -a "$RTT_OUTPUT_FILE"
    fi
fi

echo "Test completed. Latency data saved to: $RTT_OUTPUT_FILE"