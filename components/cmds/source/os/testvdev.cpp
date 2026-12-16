/****************************************************************************
 * testvdev.cpp - 测试vdev驱动的close/poll/read/write/open竞争关系
 *
 * 这个测试程序验证VFS层统一处理的close/poll/read/write/open之间的竞争关系
 * 测试场景：
 * 1. close和poll之间的竞争
 * 2. close和read之间的竞争（阻塞read）
 * 3. close和write之间的竞争
 * 4. close和open之间的竞争（文件描述符重用）
 ****************************************************************************/

#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <sys/poll.h>
#include <errno.h>
#include <pthread.h>

#include <kernel/lib/console.h>

/* 测试结果统计 */
static std::atomic<int> g_test_passed(0);
static std::atomic<int> g_test_failed(0);
static std::atomic<int> g_test_total(0);

/* 测试控制 */
static std::atomic<bool> g_test_running(true);

/* 辅助函数：打印测试结果 */
static void print_test_result(const char *test_name, bool passed, const char *details = nullptr)
{
	g_test_total++;
	if (passed) {
		g_test_passed++;
		std::cout << "[PASS] " << test_name;
		if (details) {
			std::cout << " - " << details;
		}
		std::cout << std::endl;
	} else {
		g_test_failed++;
		std::cout << "[FAIL] " << test_name;
		if (details) {
			std::cout << " - " << details;
		}
		std::cout << std::endl;
	}
}

/* 测试场景1：close和poll之间的竞争 */
static void *test_close_poll_race(void *arg)
{
	int fd = *(int *)arg;
	struct pollfd pfd;
	int ret;
	
	pfd.fd = fd;
	pfd.events = POLLIN | POLLOUT;
	
	/* 持续poll，直到测试结束 */
	while (g_test_running) {
		ret = poll(&pfd, 1, 100);  /* 100ms超时 */
		if (ret < 0) {
			if (errno == EBADF) {
				/* 文件已关闭，这是正常的 */
				print_test_result("close_poll_race", true, "poll correctly returned EBADF after close");
				break;
			} else {
				print_test_result("close_poll_race", false, "poll failed with unexpected error");
				break;
			}
		} else if (ret == 0) {
			/* 超时，继续poll */
			continue;
		} else {
			/* 有事件，继续poll */
			continue;
		}
	}
	
	return nullptr;
}

/* 测试场景2：close和read之间的竞争（阻塞read） */
static void *test_close_read_race(void *arg)
{
	int fd = *(int *)arg;
	char buffer[1024];
	ssize_t ret;
	
	/* 持续read，直到测试结束或文件关闭 */
	while (g_test_running) {
		ret = read(fd, buffer, sizeof(buffer));
		if (ret < 0) {
			if (errno == EBADF) {
				/* 文件已关闭，这是正常的 */
				print_test_result("close_read_race", true, "read correctly returned EBADF after close");
				break;
			} else if (errno == EINTR) {
				/* 被信号中断，继续read */
				continue;
			} else {
				print_test_result("close_read_race", false, "read failed with unexpected error");
				break;
			}
		} else if (ret == 0) {
			/* EOF，继续read */
			continue;
		} else {
			/* 读取到数据，继续read */
			continue;
		}
	}
	
	return nullptr;
}

/* 测试场景3：close和write之间的竞争 */
static void *test_close_write_race(void *arg)
{
	int fd = *(int *)arg;
	char buffer[1024];
	ssize_t ret;
	
	/* 填充测试数据 */
	memset(buffer, 'W', sizeof(buffer));
	
	/* 持续write，直到测试结束或文件关闭 */
	while (g_test_running) {
		ret = write(fd, buffer, sizeof(buffer));
		if (ret < 0) {
			if (errno == EBADF) {
				/* 文件已关闭，这是正常的 */
				print_test_result("close_write_race", true, "write correctly returned EBADF after close");
				break;
			} else if (errno == EAGAIN) {
				/* 缓冲区满，继续write */
				usleep(10000);  /* 等待10ms */
				continue;
			} else {
				print_test_result("close_write_race", false, "write failed with unexpected error");
				break;
			}
		} else if (ret == 0) {
			/* 没有写入数据，继续write */
			usleep(10000);  /* 等待10ms */
			continue;
		} else {
			/* 写入成功，继续write */
			continue;
		}
	}
	
	return nullptr;
}

/* 测试场景4：close和open之间的竞争（文件描述符重用） */
static void *test_close_open_race(void *arg)
{
	const char *dev_path = "/dev/vdev";
	int fd;
	
	/* 持续open/close，直到测试结束 */
	while (g_test_running) {
		fd = open(dev_path, O_RDWR);
		if (fd < 0) {
			if (errno == ENOENT) {
				/* 设备不存在，等待一下再试 */
				usleep(100000);  /* 等待100ms */
				continue;
			} else {
				print_test_result("close_open_race", false, "open failed with unexpected error");
				break;
			}
		}
		
		/* 短暂使用文件描述符 */
		usleep(1000);  /* 等待1ms */
		
		/* 关闭文件描述符 */
		if (close(fd) < 0) {
			print_test_result("close_open_race", false, "close failed");
			break;
		}
		
		/* 短暂等待 */
		usleep(1000);  /* 等待1ms */
	}
	
	return nullptr;
}

/* 主测试函数 */
static int testvdev_main(int argc, char *argv[])
{
	const char *dev_path = "/dev/vdev";
	int fd;
	pthread_t poll_thread, read_thread, write_thread, open_thread;
	int ret;
	
	std::cout << "=== VDEV驱动竞争关系测试 ===" << std::endl;
	std::cout << "测试设备: " << dev_path << std::endl;
	std::cout << std::endl;
	
	/* 打开设备 */
	fd = open(dev_path, O_RDWR);
	if (fd < 0) {
		std::cout << "[ERROR] 无法打开设备 " << dev_path 
		          << ": " << strerror(errno) << std::endl;
		return -1;
	}
	
	std::cout << "[INFO] 设备打开成功，fd=" << fd << std::endl;
	std::cout << "[INFO] 启动竞争测试线程..." << std::endl;
	
	/* 创建测试线程 */
	ret = pthread_create(&poll_thread, nullptr, test_close_poll_race, &fd);
	if (ret != 0) {
		std::cout << "[ERROR] 创建poll线程失败: " << strerror(ret) << std::endl;
		close(fd);
		return -1;
	}
	
	ret = pthread_create(&read_thread, nullptr, test_close_read_race, &fd);
	if (ret != 0) {
		std::cout << "[ERROR] 创建read线程失败: " << strerror(ret) << std::endl;
		g_test_running = false;
		pthread_join(poll_thread, nullptr);
		close(fd);
		return -1;
	}
	
	ret = pthread_create(&write_thread, nullptr, test_close_write_race, &fd);
	if (ret != 0) {
		std::cout << "[ERROR] 创建write线程失败: " << strerror(ret) << std::endl;
		g_test_running = false;
		pthread_join(poll_thread, nullptr);
		pthread_join(read_thread, nullptr);
		close(fd);
		return -1;
	}
	
	ret = pthread_create(&open_thread, nullptr, test_close_open_race, nullptr);
	if (ret != 0) {
		std::cout << "[ERROR] 创建open线程失败: " << strerror(ret) << std::endl;
		g_test_running = false;
		pthread_join(poll_thread, nullptr);
		pthread_join(read_thread, nullptr);
		pthread_join(write_thread, nullptr);
		close(fd);
		return -1;
	}
	
	/* 让线程运行一段时间 */
	std::cout << "[INFO] 测试运行中（5秒）..." << std::endl;
	std::this_thread::sleep_for(std::chrono::seconds(5));
	
	/* 关闭文件描述符，触发竞争 */
	std::cout << "[INFO] 关闭文件描述符，触发竞争..." << std::endl;
	if (close(fd) < 0) {
		std::cout << "[ERROR] close失败: " << strerror(errno) << std::endl;
	}
	
	/* 等待一段时间，让所有线程检测到文件关闭 */
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	
	/* 停止测试 */
	std::cout << "[INFO] 停止测试..." << std::endl;
	g_test_running = false;
	
	/* 等待所有线程退出 */
	pthread_join(poll_thread, nullptr);
	pthread_join(read_thread, nullptr);
	pthread_join(write_thread, nullptr);
	pthread_join(open_thread, nullptr);
	
	/* 打印测试结果 */
	std::cout << std::endl;
	std::cout << "=== 测试结果 ===" << std::endl;
	std::cout << "总测试数: " << g_test_total << std::endl;
	std::cout << "通过: " << g_test_passed << std::endl;
	std::cout << "失败: " << g_test_failed << std::endl;
	
	if (g_test_failed == 0) {
		std::cout << "[SUCCESS] 所有测试通过！" << std::endl;
		return 0;
	} else {
		std::cout << "[FAILURE] 部分测试失败！" << std::endl;
		return -1;
	}
}

CONSOLE_CMD(testvdev, "os", testvdev_main, CONSOLE_CMD_MODE_SELF, "test vdev driver close/poll/read/write/open race conditions")

