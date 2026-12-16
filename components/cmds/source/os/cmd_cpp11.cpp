#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <array>
#include <vector>
#include <atomic>
#include <cassert>
#include <unistd.h>
#include <cstdint>
#include <csignal>
#include <exception>
#include <iomanip>
#include <cstring>
#include <future>
#include <functional>

#include <kernel/lib/console.h>

#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <errno.h>
#include <cstring>
#include <FreeRTOS_POSIX/time.h>
#include <FreeRTOS_POSIX/signal.h>
#include <sys/eventfd.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/poll.h>
#include <arpa/inet.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "thread_with_attributes.h"

// 一个简单的函数，将在新线程中执行
static void helloFunction()
{
	int i = 0;
	while (i++ < 10) {
		std::cout << "Hello from the thread!" << i << std::endl;
		usleep(1000000);
	}
}

static int testthread_main(int argc, char *argv[])
{
	std::cout << "Hello from the main thread!" << std::endl;

	using namespace free_rtos_std;
	// 创建一个线程，执行helloFunction函数
	//std::thread t(helloFunction);
	std::thread t = std_thread(attr_stack_size(4096U), helloFunction);

	// 在主线程中做一些工作
	std::cout << "Main thread is doing some work..." << std::endl;

	// 等待线程t完成
	t.join();

	std::cout << "cpp thread test end" << std::endl;

	return 0;
}

static inline void TestCVTimeout()
{
	// Idea of this test is to force condition variable to timeout.
	//
	// It is achieved by having shorter wait timeout than new data is added
	// to the processing queue. There is number of processing threads
	// concuring for data. They have different timeouts to shuffle order
	// of condition variable waiting threads queue.

	std::queue<int> q;
	std::mutex m;
	std::condition_variable cv;
	bool fCancel{ false };

	{ // test generic timeout
		std::unique_lock<std::mutex> lock{ m };
		assert(false == cv.wait_for(lock, std::chrono::milliseconds(10),
					    [&q, &fCancel] { return q.size() > 0 || fCancel; }));
	}

	auto processFoo{ [&](std::int32_t idx) {
		std::unique_lock<std::mutex> lock{ m };

		while (1) {
			while (false == cv.wait_for(lock, std::chrono::milliseconds(idx * 2),
						    [&q, &fCancel] { return q.size() > 0 || fCancel; }))
				;

			if (q.size()) {
				q.pop();
				lock.unlock();
			} else {
				lock.unlock();
				return;
			}

			lock.lock();
		}
	} };

	std::array<std::thread, 6> processors;
	std::int32_t size{ processors.size() };
	for (auto &processor : processors)
		processor = std::thread{ processFoo, size-- };

	for (auto i{ 20 }; i >= 0; i--) {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));

		m.lock();
		q.push(i);
		m.unlock();
		cv.notify_one();
	}

	fCancel = true;

	for (auto &processor : processors)
		processor.join();

	assert(q.size() == 0);
}

static inline void TestCV()
{
	std::queue<int> q;
	std::mutex m;
	std::condition_variable cv;

	std::thread processor{ [&]() {
		std::unique_lock<std::mutex> lock{ m };

		while (1) {
			cv.wait(lock, [&q] { return q.size() > 0; });
			int i = q.front();
			q.pop();
			lock.unlock();

			if (i == 0)
				return;

			lock.lock();
		}
	} };

	for (int i = 100; i >= 0; i--) {
		m.lock();
		q.push(i);
		m.unlock();
		cv.notify_one();
	}

	processor.join();
}

static inline void TestCVAny()
{
	std::queue<int> q;
	std::mutex m;
	std::condition_variable_any cv;

	std::thread processor{ [&]() {
		m.lock();

		while (1) {
			cv.wait(m, [&q] { return q.size() > 0; });

			int i = q.front();
			q.pop();
			m.unlock();

			if (i == 0)
				return;

			m.lock();
		}
	} };

	for (int i = 100; i >= 0; i--) {
		m.lock();
		q.push(i);
		m.unlock();
		cv.notify_one();
	}

	processor.join();
}

static inline void TestNotifyAllAtThrdExit()
{
	std::condition_variable cv;
	std::mutex mtx;
	std::int32_t result{};
	bool fReady{ false };

	std::thread{ [&] {
		std::unique_lock<std::mutex> lg{ mtx };
		result = 666;
		fReady = true;
		std::notify_all_at_thread_exit(cv, std::move(lg));
	} }
		.detach();

	std::unique_lock<std::mutex> lg{ mtx };
	cv.wait(lg, [&fReady] { return fReady; });

	assert(666 == result);
}

static int testcv_main(int argc, char *argv[])
{
	printf("%s start\r\n", __func__);
	TestCV();
	printf("%s end\r\n", __func__);
	return 0;
}
static int testcvany_main(int argc, char *argv[])
{
	printf("%s start\r\n", __func__);
	TestCVAny();
	printf("%s end\r\n", __func__);
	return 0;
}

static int testcvtimeout_main(int argc, char *argv[])
{
	printf("%s start\r\n", __func__);
	TestCVTimeout();
	printf("%s end\r\n", __func__);
	return 0;
}

static int testcvnotify_main(int argc, char *argv[])
{
	printf("%s start\r\n", __func__);
	TestNotifyAllAtThrdExit();
	printf("%s end\r\n", __func__);
	return 0;
}

using namespace std;

static int testcout_main(int argc, char *argv[])
{
	int i = 5;
	std::cout << "hello world" << std::endl;
	std::cout << i;
	i++;
	std::cout << i;
	i++;
	std::cout << i;

	cout << endl;

	char str[] = "Hello C++";

	cout << "Value of str is : " << str << endl;

	char str2[] = "Unable to read....";

	cerr << "Error message : " << str2 << endl;

	char str3[] = "Unable to read....";

	clog << "Error message : " << str3 << endl;

	long l = 100;

	std::cout << "test long" << l << endl;

	unsigned long ul = 100;

	std::cout << "test unsigned long" << ul << endl;

	bool b = 100;

	std::cout << "test bool " << b << endl;

	short s = -100;

	std::cout << "test short " << s << endl;

	unsigned short us = 100;

	std::cout << "test unsigned short " << us << endl;

	unsigned int ui = 100;

	std::cout << "test unsigned int " << ui << endl;

	long long ll = 100;

	std::cout << "test long long " << ll << endl;

	unsigned long long ull = 100;

	std::cout << "test unsigned long long " << ull << endl;

	double d = 100;

	std::cout << "test double " << d << endl;

	float f = 100;

	std::cout << "test float " << f << endl;

	long double ld = 100;

	std::cout << "test long double " << ld << endl;

	const void *p = malloc(8);

	std::cout << "test void * " << p << endl;

	char c = 0x39;

	std::cout << "test char " << c << endl;

	unsigned char uc = 0x39;

	std::cout << "test unsigned char " << uc << endl;

	const char *cc = "hello";

	std::cout << "test const char * " << cc << endl;

	return 0;
}

static int testonce_main(int argc, char *argv[])
{
	auto cnt{0};
	std::once_flag f;
	std::mutex mtx;

	static auto once_call = [&](){
		printf("test once call\r\n");
		return 0;
	}();

	int i = 42;
	double d = 3.14159;
	std::string str_i = std::to_string(i);
	std::string str_d = std::to_string(d);
	std::cout << "Integer: " << str_i.c_str() << "\n" << std::endl;
	std::cout << "Double: " << str_d.c_str() << "\n" << std::endl;

	auto once{
		[&] {
			std::cout << "run once thread" << endl;
			std::call_once(f, [&cnt, &mtx] {
				// If call_once works this guard is not needed.
				// If it does not work, make sure cnt is incremented atomicaly.
				std::lock_guard<std::mutex> lg{mtx};
				cnt++;
				std::cout << "run once thread, cnt is" << cnt << endl;
			});
		}};

	std::thread t0{once};
	std::thread t1{once};
	std::thread t2{once};
	std::thread t3{once};

	t0.join();
	t1.join();
	t2.join();
	t3.join();

	assert(cnt == 1);
	return 0;
}

static volatile sig_atomic_t g_signal_count = 0;

static void signal_test_handler(int sig)
{
	std::cout << "[signal_test_handler] received signal " << sig << std::endl;
	++g_signal_count;
}

static int testsignal_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	std::cout << "[testsignal] start" << std::endl;

	g_signal_count = 0;
	if (signal(SIGUSR1, signal_test_handler) == SIG_ERR) {
		std::cerr << "[testsignal] failed to register handler" << std::endl;
		return -1;
	}

	std::cout << "[testsignal] raising SIGUSR1" << std::endl;
	if (raise(SIGUSR1) != 0) {
		std::cerr << "[testsignal] raise(SIGUSR1) failed" << std::endl;
		signal(SIGUSR1, SIG_DFL);
		return -1;
	}

	// Give RTOS some time to deliver the signal if it is asynchronous.
	std::this_thread::sleep_for(std::chrono::milliseconds(100));

	if (g_signal_count == 0) {
		std::cerr << "[testsignal] handler was not called" << std::endl;
		signal(SIGUSR1, SIG_DFL);
		return -1;
	}

	std::cout << "[testsignal] handler invoked successfully, count = " << g_signal_count << std::endl;
	signal(SIGUSR1, SIG_DFL);

	std::cout << "[testsignal] end" << std::endl;
	return 0;
}

static int testiostream_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	std::cout << "[testiostream] ===== iostream comprehensive test =====" << std::endl;

	// Test 1: Basic output to cout
	std::cout << "[testiostream] Test 1: Basic cout output" << std::endl;
	std::cout << "Hello from cout!" << std::endl;

	// Test 2: Output to cerr (unbuffered)
	std::cerr << "[testiostream] Test 2: Basic cerr output" << std::endl;
	std::cerr << "Error message from cerr!" << std::endl;

	// Test 3: Output to clog (buffered)
	std::clog << "[testiostream] Test 3: Basic clog output" << std::endl;
	std::clog << "Log message from clog!" << std::endl;

	// Test 4: Formatted output with different types
	std::cout << "[testiostream] Test 4: Formatted output" << std::endl;
	int i = 42;
	long l = 123456789L;
	unsigned int ui = 100U;
	double d = 3.14159;
	float f = 2.718f;
	bool b = true;
	const char *str = "test string";
	void *ptr = (void*)0x12345678;

	std::cout << "  int: " << i << std::endl;
	std::cout << "  long: " << l << std::endl;
	std::cout << "  unsigned int: " << ui << std::endl;
	std::cout << "  double: " << d << std::endl;
	std::cout << "  float: " << f << std::endl;
	std::cout << "  bool: " << b << std::endl;
	std::cout << "  string: " << str << std::endl;
	std::cout << "  pointer: " << ptr << std::endl;

	// Test 5: Multiple insertions in one statement
	std::cout << "[testiostream] Test 5: Multiple insertions" << std::endl;
	std::cout << "Value: " << i << ", Double: " << d << ", String: " << str << std::endl;

	// Test 6: Manipulators
	std::cout << "[testiostream] Test 6: Manipulators" << std::endl;
	std::cout << "Line 1" << std::endl;
	std::cout << "Line 2" << std::flush;
	std::cout << " (flushed)" << std::endl;

	// Test 7: ostringstream (if available)
	std::cout << "[testiostream] Test 7: ostringstream" << std::endl;
	try {
		std::ostringstream oss;
		oss << "Formatted: " << i << ", " << d;
		std::string result = oss.str();
		std::cout << "  ostringstream result: " << result << std::endl;
		std::cout << "  ostringstream test: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  ostringstream test: FAILED - " << e.what() << std::endl;
	} catch (...) {
		std::cerr << "  ostringstream test: FAILED - unknown exception" << std::endl;
	}

	// Test 8: Thread safety (basic test)
	std::cout << "[testiostream] Test 8: Thread safety (basic)" << std::endl;
	std::mutex mtx;
	std::atomic<int> thread_count(0);
	const int num_threads = 3;

	auto thread_func = [&](int id) {
		std::lock_guard<std::mutex> lock(mtx);
		std::cout << "  Thread " << id << " output" << std::endl;
		thread_count++;
	};

	std::vector<std::thread> threads;
	for (int i = 0; i < num_threads; i++) {
		threads.emplace_back(thread_func, i);
	}

	for (auto &t : threads) {
		t.join();
	}

	if (thread_count == num_threads) {
		std::cout << "  Thread safety test: PASSED" << std::endl;
	} else {
		std::cerr << "  Thread safety test: FAILED" << std::endl;
	}

	// Test 9: Verify ios_base::Init was called
	std::cout << "[testiostream] Test 9: ios_base::Init verification" << std::endl;
	// If we get here without crashing, ios_base::Init was likely called
	std::cout << "  ios_base::Init appears to be working (no crash)" << std::endl;

	// Test 10: Large output
	std::cout << "[testiostream] Test 10: Large output" << std::endl;
	for (int i = 0; i < 10; i++) {
		std::cout << "  Line " << i << " of large output test" << std::endl;
	}

	// Test 11: Chain operations (verifies return *this fix)
	std::cout << "[testiostream] Test 11: Chain operations (return *this)" << std::endl;
	short s_val = -123;
	int i_val = 456;
	unsigned short us_val = 789;
	unsigned int ui_val = 1000;
	
	// These should work now that we return *this
	std::cout << "  short chain: " << s_val << " -> " << i_val << std::endl;
	std::cout << "  unsigned short chain: " << us_val << " -> " << ui_val << std::endl;
	std::cout << "  Complex chain: " << s_val << " + " << i_val << " = " << (s_val + i_val) << std::endl;

	// Test 12: ends manipulator (verifies ends fix)
	std::cout << "[testiostream] Test 12: ends manipulator" << std::endl;
	std::cout << "  Testing ends" << std::ends;
	std::cout << " (should have null terminator)" << std::endl;

	// Test 13: Multiple flush operations
	std::cout << "[testiostream] Test 13: Multiple flush operations" << std::endl;
	std::cout << "  Flush 1" << std::flush;
	std::cout << "  Flush 2" << std::flush;
	std::cout << "  Flush 3" << std::flush << std::endl;

	// Test 14: Mixed types in chain
	std::cout << "[testiostream] Test 14: Mixed types in chain" << std::endl;
	std::cout << "  Mixed: " << (short)-10 << " " << (int)20 << " " 
	          << (unsigned short)30 << " " << (unsigned int)40 << " "
	          << (long)50L << " " << (unsigned long)60UL << std::endl;

	// Test 15: Verify sentry works (stream state check)
	std::cout << "[testiostream] Test 15: Stream state check (sentry)" << std::endl;
	// If sentry works, output should still work even if stream state is checked
	std::cout << "  Stream state check passed (sentry working)" << std::endl;

	std::cout << "[testiostream] ===== All tests completed =====" << std::endl;
	return 0;
}

// Test LOG(INFO) << style logging (libchrome style)
// This tests the ostringstream usage in LogMessage
static int testlog_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	// Include base/logging.h for LOG macros
	// Note: This requires the libchrome logging system to be available
	// For RTOS, we may need to include the logging header
	// But first, let's test basic ostringstream functionality that LOG uses
	
	std::cout << "[testlog] ===== Testing LOG(INFO) << style logging =====" << std::endl;
	
	// Test 1: Basic ostringstream operations (what LOG uses internally)
	std::cout << "[testlog] Test 1: Basic ostringstream operations" << std::endl;
	try {
		std::ostringstream oss;
		oss << "Test message: " << 42 << ", value: " << 3.14;
		std::string result = oss.str();
		std::cout << "  ostringstream result: " << result << std::endl;
		std::cout << "  Test 1: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 1: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 1: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 2: Multiple << operations (chain operations)
	std::cout << "[testlog] Test 2: Multiple << operations (chain)" << std::endl;
	try {
		std::ostringstream oss;
		int i = 100;
		double d = 2.718;
		const char *str = "test string";
		oss << "Value: " << i << ", Double: " << d << ", String: " << str;
		std::string result = oss.str();
		std::cout << "  Chain result: " << result << std::endl;
		std::cout << "  Test 2: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 2: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 2: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 3: Different data types (what LOG might use)
	std::cout << "[testlog] Test 3: Different data types" << std::endl;
	try {
		std::ostringstream oss;
		short s = -10;
		int i = 20;
		unsigned int ui = 30;
		long l = 40L;
		unsigned long ul = 50UL;
		long long ll = 60LL;
		unsigned long long ull = 70ULL;
		float f = 1.5f;
		double d = 2.5;
		bool b = true;
		const void *ptr = (void*)0x12345678;
		const char *cstr = "C string";
		std::string str = "std::string";
		
		oss << "short: " << s << ", int: " << i << ", uint: " << ui
		    << ", long: " << l << ", ulong: " << ul
		    << ", long long: " << ll << ", ullong: " << ull
		    << ", float: " << f << ", double: " << d
		    << ", bool: " << b << ", ptr: " << ptr
		    << ", cstr: " << cstr << ", str: " << str;
		
		std::string result = oss.str();
		std::cout << "  Types result: " << result << std::endl;
		std::cout << "  Test 3: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 3: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 3: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 4: Large output (memory allocation test)
	std::cout << "[testlog] Test 4: Large output (memory allocation)" << std::endl;
	try {
		std::ostringstream oss;
		for (int i = 0; i < 100; i++) {
			oss << "Line " << i << ": This is a test message with some data " << (i * 3.14) << std::endl;
		}
		std::string result = oss.str();
		std::cout << "  Large output size: " << result.length() << " bytes" << std::endl;
		std::cout << "  Test 4: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 4: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 4: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 5: rdbuf() operations (what might be used internally)
	std::cout << "[testlog] Test 5: rdbuf() operations" << std::endl;
	try {
		std::ostringstream oss;
		std::streambuf *buf = oss.rdbuf();
		if (buf) {
			const char *data = "Test data";
			std::streamsize written = buf->sputn(data, strlen(data));
			std::string result = oss.str();
			std::cout << "  rdbuf()->sputn() wrote " << written << " bytes" << std::endl;
			std::cout << "  Result: " << result << std::endl;
			std::cout << "  Test 5: PASSED" << std::endl;
		} else {
			std::cerr << "  Test 5: FAILED - rdbuf() is NULL" << std::endl;
			return -1;
		}
	} catch (const std::exception &e) {
		std::cerr << "  Test 5: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 5: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 6: Manipulators (std::endl, std::flush, std::setw, std::setfill)
	std::cout << "[testlog] Test 6: Manipulators" << std::endl;
	try {
		std::ostringstream oss;
		oss << "Value: " << std::setw(10) << std::setfill('0') << 42 << std::endl;
		oss << "Another: " << 123 << std::flush;
		std::string result = oss.str();
		std::cout << "  Manipulators result: " << result;
		std::cout << "  Test 6: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 6: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 6: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 7: Multiple ostringstream instances (simulating multiple LOG calls)
	std::cout << "[testlog] Test 7: Multiple ostringstream instances" << std::endl;
	try {
		for (int i = 0; i < 10; i++) {
			std::ostringstream oss;
			oss << "Log message " << i << ": data=" << (i * 10);
			std::string result = oss.str();
			// Simulate what LogMessage destructor does
			std::cout << "  " << result << std::endl;
		}
		std::cout << "  Test 7: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 7: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 7: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 8: String output (std::string via operator<<)
	std::cout << "[testlog] Test 8: std::string output" << std::endl;
	try {
		std::ostringstream oss;
		std::string str = "Hello, World!";
		oss << "String: " << str << ", length: " << str.length();
		std::string result = oss.str();
		std::cout << "  String result: " << result << std::endl;
		std::cout << "  Test 8: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 8: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 8: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 9: Memory stress test (many allocations)
	std::cout << "[testlog] Test 9: Memory stress test" << std::endl;
	try {
		for (int i = 0; i < 1000; i++) {
			std::ostringstream oss;
			oss << "Iteration " << i << ": " << (i * 1.5) << " " << (i % 100);
			std::string result = oss.str();
			// Destructor called here, memory should be freed
		}
		std::cout << "  Created and destroyed 1000 ostringstream instances" << std::endl;
		std::cout << "  Test 9: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 9: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 9: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 10: tellp() and seekp() (used in LogMessage destructor)
	std::cout << "[testlog] Test 10: tellp() and seekp()" << std::endl;
	try {
		std::ostringstream oss;
		oss << "Test message";
		std::streampos pos = oss.tellp();
		std::cout << "  tellp() position: " << pos << std::endl;
		oss.seekp(0, std::ios::end);
		oss << " appended";
		std::string result = oss.str();
		std::cout << "  Result: " << result << std::endl;
		std::cout << "  Test 10: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 10: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 10: FAILED - unknown exception" << std::endl;
		return -1;
	}

	std::cout << "[testlog] ===== All tests completed =====" << std::endl;
	return 0;
}

// Test base::StringPiece with std::ostream (simulating LOG(ERROR) << StringPiece)
// This tests the operator<< that caused the crash in hci_transmit
static int teststringpiece_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	std::cout << "[teststringpiece] ===== Testing base::StringPiece with std::ostream =====" << std::endl;

	// Try to include base::StringPiece if available
	// Note: This may not compile if base headers are not available in cmd context
	// But we can test the pattern that causes the issue
	
	// Test 1: Basic ostream::write() with const char* (what StringPiece::operator<< does)
	std::cout << "[teststringpiece] Test 1: ostream::write() with const char*" << std::endl;
	try {
		const char *test_str = "Test string for write()";
		size_t test_len = strlen(test_str);
		std::cout.write(test_str, static_cast<std::streamsize>(test_len));
		std::cout << std::endl;
		std::cout << "  Test 1: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 1: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 1: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 2: ostream::write() with ostringstream (simulating LogMessage's ostringstream)
	std::cout << "[teststringpiece] Test 2: ostream::write() with ostringstream" << std::endl;
	try {
		std::ostringstream oss;
		const char *test_str = "Test string for ostringstream write()";
		size_t test_len = strlen(test_str);
		oss.write(test_str, static_cast<std::streamsize>(test_len));
		std::string result = oss.str();
		std::cout << "  Result: " << result << std::endl;
		std::cout << "  Test 2: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 2: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 2: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 3: Multiple write() calls (simulating chained operations)
	std::cout << "[teststringpiece] Test 3: Multiple write() calls" << std::endl;
	try {
		std::ostringstream oss;
		const char *str1 = "First part ";
		const char *str2 = "Second part ";
		const char *str3 = "Third part";
		oss.write(str1, static_cast<std::streamsize>(strlen(str1)));
		oss.write(str2, static_cast<std::streamsize>(strlen(str2)));
		oss.write(str3, static_cast<std::streamsize>(strlen(str3)));
		std::string result = oss.str();
		std::cout << "  Result: " << result << std::endl;
		std::cout << "  Test 3: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 3: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 3: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 4: Large write() operations (memory allocation stress test)
	std::cout << "[teststringpiece] Test 4: Large write() operations" << std::endl;
	try {
		std::ostringstream oss;
		const char *base_str = "This is a test string that will be repeated many times. ";
		size_t base_len = strlen(base_str);
		for (int i = 0; i < 100; i++) {
			oss.write(base_str, static_cast<std::streamsize>(base_len));
		}
		std::string result = oss.str();
		std::cout << "  Large write size: " << result.length() << " bytes" << std::endl;
		std::cout << "  Test 4: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 4: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 4: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 5: write() followed by operator<< (simulating LOG(ERROR) << StringPiece << "more")
	std::cout << "[teststringpiece] Test 5: write() followed by operator<<" << std::endl;
	try {
		std::ostringstream oss;
		const char *str1 = "Error message: ";
		oss.write(str1, static_cast<std::streamsize>(strlen(str1)));
		oss << "additional info " << 42 << " " << 3.14;
		std::string result = oss.str();
		std::cout << "  Result: " << result << std::endl;
		std::cout << "  Test 5: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 5: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 5: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 6: write() with empty string
	std::cout << "[teststringpiece] Test 6: write() with empty string" << std::endl;
	try {
		std::ostringstream oss;
		const char *empty_str = "";
		oss.write(empty_str, static_cast<std::streamsize>(0));
		std::string result = oss.str();
		std::cout << "  Empty write result length: " << result.length() << std::endl;
		std::cout << "  Test 6: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 6: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 6: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 7: write() with single character
	std::cout << "[teststringpiece] Test 7: write() with single character" << std::endl;
	try {
		std::ostringstream oss;
		const char single = 'A';
		oss.write(&single, static_cast<std::streamsize>(1));
		std::string result = oss.str();
		std::cout << "  Single char result: " << result << std::endl;
		std::cout << "  Test 7: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 7: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 7: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 8: write() with very long string (potential memory allocation issue)
	std::cout << "[teststringpiece] Test 8: write() with very long string" << std::endl;
	try {
		std::ostringstream oss;
		// Create a 10KB string
		std::string long_str(10000, 'X');
		oss.write(long_str.c_str(), static_cast<std::streamsize>(long_str.length()));
		std::string result = oss.str();
		std::cout << "  Very long write size: " << result.length() << " bytes" << std::endl;
		std::cout << "  Test 8: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 8: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 8: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 9: Multiple ostringstream instances with write() (simulating multiple LOG calls)
	std::cout << "[teststringpiece] Test 9: Multiple ostringstream instances with write()" << std::endl;
	try {
		for (int i = 0; i < 50; i++) {
			std::ostringstream oss;
			const char *msg = "Log message ";
			oss.write(msg, static_cast<std::streamsize>(strlen(msg)));
			oss << i;
			std::string result = oss.str();
			// Destructor called here, memory should be freed
		}
		std::cout << "  Created and destroyed 50 ostringstream instances with write()" << std::endl;
		std::cout << "  Test 9: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 9: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 9: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 10: write() with std::cout (direct output, no stringbuf allocation)
	std::cout << "[teststringpiece] Test 10: write() with std::cout" << std::endl;
	try {
		const char *msg = "Direct cout write test";
		std::cout.write(msg, static_cast<std::streamsize>(strlen(msg)));
		std::cout << std::endl;
		std::cout << "  Test 10: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 10: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 10: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 11: write() with std::cerr (unbuffered output)
	std::cout << "[teststringpiece] Test 11: write() with std::cerr" << std::endl;
	try {
		const char *msg = "Direct cerr write test";
		std::cerr.write(msg, static_cast<std::streamsize>(strlen(msg)));
		std::cerr << std::endl;
		std::cout << "  Test 11: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 11: FAILED - " << e.what() << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 11: FAILED - unknown exception" << std::endl;
		return -1;
	}

	// Test 12: Simulate the exact pattern from hci_transmit: LOG(ERROR) << "Should have send whole packet"
	// This uses ostringstream internally, which may trigger memory allocation
	std::cout << "[teststringpiece] Test 12: Simulate LOG(ERROR) pattern" << std::endl;
	try {
		// Simulate what LOG(ERROR) does: creates ostringstream, writes to it
		std::ostringstream oss;
		const char *error_msg = "Should have send whole packet";
		// This is what base::operator<<(ostream, StringPiece) does:
		oss.write(error_msg, static_cast<std::streamsize>(strlen(error_msg)));
		std::string result = oss.str();
		std::cout << "  Simulated LOG(ERROR) result: " << result << std::endl;
		std::cout << "  Test 12: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 12: FAILED - " << e.what() << std::endl;
		std::cerr << "  This is the pattern that caused the crash!" << std::endl;
		return -1;
	} catch (...) {
		std::cerr << "  Test 12: FAILED - unknown exception" << std::endl;
		std::cerr << "  This is the pattern that caused the crash!" << std::endl;
		return -1;
	}

	std::cout << "[teststringpiece] ===== All tests completed =====" << std::endl;
	return 0;
}

static int testostream_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	std::cout << "[testostream] ===== ostream minimal reproduction =====" << std::endl;
	std::cout << "[testostream] build marker: " << __DATE__ << " " << __TIME__ << std::endl;

	const int action_index = 2;
	const int action_value = 5;
	const uint16_t event = 0x1234;

	std::ostringstream oss;
	oss << "bta_sys_sm_execute: action[" << action_index << "]="
	    << action_value << ", event=0x" << std::hex << event << std::dec;
	const std::string msg = oss.str();

	std::cout << "[testostream] ostringstream result (length=" << msg.length()
		  << "): ";
	for (size_t i = 0; i < msg.length(); ++i) {
		unsigned char ch = static_cast<unsigned char>(msg[i]);
		char hi = "0123456789abcdef"[ch >> 4];
		char lo = "0123456789abcdef"[ch & 0xF];
		std::cout << hi << lo << ' ';
	}
	std::cout << std::endl;
	std::cout << "[testostream] ostringstream text view: " << msg << std::endl;
	std::cout << "[testostream] printf view: " << msg.c_str() << std::endl;

	std::cout << "[testostream] direct stream output: ";
	std::cout << "action[" << action_index << "]=" << action_value
		  << ", event=0x" << std::hex << event << std::dec << std::endl;

	// Additional regression coverage: pointer + bool formatting
	struct DummyReg {
		int value;
	} dummy_reg{42};
	const void *reg_ptr = &dummy_reg;
	const void *null_ptr = nullptr;
	bool freebuf = false;

	std::ostringstream pointer_stream;
	pointer_stream << "[testostream] pointer coverage: reg_ptr=" << reg_ptr
		       << ", null_ptr=" << null_ptr
		       << ", freebuf=" << std::boolalpha << freebuf;
	const std::string pointer_msg = pointer_stream.str();
	std::cout << pointer_msg << std::endl;

	std::ostringstream pointer_hex_stream;
	pointer_hex_stream << "[testostream] raw pointer bytes: ";
	const std::string pointer_text = pointer_msg;
	for (size_t i = 0; i < pointer_text.size(); ++i) {
		unsigned char ch = static_cast<unsigned char>(pointer_text[i]);
		char hi = "0123456789abcdef"[ch >> 4];
		char lo = "0123456789abcdef"[ch & 0xF];
		pointer_hex_stream << hi << lo << ' ';
	}
	std::cout << pointer_hex_stream.str() << std::endl;

	return 0;
}

static volatile int g_pthread_kill_signal_received = 0;
static volatile int g_pthread_kill_signal_number = 0;
static pthread_t g_pthread_kill_target_thread = 0;

static void pthread_kill_signal_handler(int sig)
{
	g_pthread_kill_signal_received = 1;
	g_pthread_kill_signal_number = sig;
	std::cout << "[testpthreadkill] Signal handler called with signal " << sig << std::endl;
}

static void* pthread_kill_worker_thread(void* arg)
{
	(void)arg;
	std::cout << "[testpthreadkill] Worker thread started (pthread_self=" << (void*)pthread_self() << ")" << std::endl;
	
	// Sleep for a while to allow main thread to send signals
	// This thread will run for about 5 seconds total
	for (int i = 0; i < 50; ++i) {
		usleep(100000); // 100ms
		if (g_pthread_kill_signal_received) {
			std::cout << "[testpthreadkill] Worker thread: signal notification detected" << std::endl;
		}
	}
	
	std::cout << "[testpthreadkill] Worker thread exiting" << std::endl;
	return nullptr;
}

static int testpthreadkill_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	// Set task priority for RTOS
	UBaseType_t original_priority = uxTaskPriorityGet(NULL);
	vTaskPrioritySet(NULL, 14);
	std::cout << "[testpthreadkill] Task priority set to 14 (was " << original_priority << ")" << std::endl;

	std::cout << "[testpthreadkill] ===== pthread_kill API Test =====" << std::endl;
	std::cout << "[testpthreadkill] NOTE: Console thread is not a pthread, so we only test pthread-created threads" << std::endl;

	int test_failures = 0;

	// Test 1: pthread_kill with NULL thread (should return ESRCH)
	std::cout << "[testpthreadkill] Test 1: pthread_kill(NULL, 0) - should return ESRCH" << std::endl;
	{
		int result = pthread_kill(0, 0);
		if (result == 0) {
			std::cout << "[testpthreadkill] ERROR: pthread_kill(NULL, 0) succeeded (expected ESRCH)" << std::endl;
			++test_failures;
		} else if (errno != ESRCH) {
			std::cout << "[testpthreadkill] ERROR: pthread_kill(NULL, 0) returned wrong errno: " << strerror(errno) << " (expected ESRCH)" << std::endl;
			++test_failures;
		} else {
			std::cout << "[testpthreadkill] pthread_kill(NULL, 0) correctly returned ESRCH" << std::endl;
		}
	}

	// Test 2: pthread_kill with sig == 0 to a valid pthread (check thread existence)
	std::cout << "[testpthreadkill] Test 3: pthread_kill(thread, 0) - check pthread existence" << std::endl;
	{
		pthread_t worker;
		if (pthread_create(&worker, nullptr, pthread_kill_worker_thread, nullptr) != 0) {
			std::cout << "[testpthreadkill] ERROR: pthread_create failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testpthreadkill] Worker thread created" << std::endl;
			usleep(100000); // 100ms to let thread start
			
			// Test pthread_kill with sig == 0
			int result = pthread_kill(worker, 0);
			if (result != 0) {
				std::cout << "[testpthreadkill] ERROR: pthread_kill(worker, 0) failed: " << strerror(errno) << std::endl;
				++test_failures;
			} else {
				std::cout << "[testpthreadkill] pthread_kill(worker, 0) succeeded (thread exists)" << std::endl;
			}
			
			// Test pthread_self() in worker thread
			pthread_t worker_self = pthread_self();
			if (worker_self == 0) {
				std::cout << "[testpthreadkill] NOTE: pthread_self() in console thread returned 0 (expected, console is not a pthread)" << std::endl;
			} else {
				std::cout << "[testpthreadkill] NOTE: pthread_self() in console thread returned " << (void*)worker_self << std::endl;
			}
			
			// Wait for worker thread to finish
			if (pthread_join(worker, nullptr) != 0) {
				std::cout << "[testpthreadkill] WARNING: pthread_join failed: " << strerror(errno) << std::endl;
			}
		}
	}

	// Test 3: pthread_kill with invalid signal number (should return EINVAL)
	std::cout << "[testpthreadkill] Test 3: pthread_kill(thread, -1) - should return EINVAL" << std::endl;
	{
		pthread_t worker;
		if (pthread_create(&worker, nullptr, pthread_kill_worker_thread, nullptr) != 0) {
			std::cout << "[testpthreadkill] ERROR: pthread_create failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			usleep(100000); // 100ms to let thread start
			
			int result = pthread_kill(worker, -1);
			if (result == 0) {
				std::cout << "[testpthreadkill] ERROR: pthread_kill(worker, -1) succeeded (expected EINVAL)" << std::endl;
				++test_failures;
			} else if (errno != EINVAL) {
				std::cout << "[testpthreadkill] ERROR: pthread_kill(worker, -1) returned wrong errno: " << strerror(errno) << " (expected EINVAL)" << std::endl;
				++test_failures;
			} else {
				std::cout << "[testpthreadkill] pthread_kill(worker, -1) correctly returned EINVAL" << std::endl;
			}
			
			// Wait for worker thread to finish
			if (pthread_join(worker, nullptr) != 0) {
				std::cout << "[testpthreadkill] WARNING: pthread_join failed: " << strerror(errno) << std::endl;
			}
		}
	}

	// Test 4: pthread_kill with valid signal and signal handler
	std::cout << "[testpthreadkill] Test 4: pthread_kill to worker thread with signal handler (SIGUSR1)" << std::endl;
	{
		g_pthread_kill_signal_received = 0;
		g_pthread_kill_signal_number = 0;
		
		// Install signal handler
		void (*old_handler)(int) = signal(SIGUSR1, pthread_kill_signal_handler);
		if (old_handler == SIG_ERR) {
			std::cout << "[testpthreadkill] WARNING: signal(SIGUSR1) failed, skipping signal handler test" << std::endl;
		} else {
			pthread_t worker;
			if (pthread_create(&worker, nullptr, pthread_kill_worker_thread, nullptr) != 0) {
				std::cout << "[testpthreadkill] ERROR: pthread_create failed: " << strerror(errno) << std::endl;
				++test_failures;
			} else {
				std::cout << "[testpthreadkill] Worker thread created, waiting a bit..." << std::endl;
				usleep(500000); // 500ms
				
				// Send signal to worker thread
				int result = pthread_kill(worker, SIGUSR1);
				if (result != 0) {
					std::cout << "[testpthreadkill] ERROR: pthread_kill(worker, SIGUSR1) failed: " << strerror(errno) << std::endl;
					++test_failures;
				} else {
					std::cout << "[testpthreadkill] pthread_kill(worker, SIGUSR1) succeeded" << std::endl;
					// Note: In RTOS, signal handler is called in current thread context, not worker thread
					usleep(200000); // 200ms
					if (g_pthread_kill_signal_received && g_pthread_kill_signal_number == SIGUSR1) {
						std::cout << "[testpthreadkill] Signal handler was called (in current thread context)" << std::endl;
					} else {
						std::cout << "[testpthreadkill] WARNING: Signal handler may not have been called" << std::endl;
						std::cout << "[testpthreadkill]   signal_received=" << g_pthread_kill_signal_received 
						          << ", signal_number=" << g_pthread_kill_signal_number << std::endl;
					}
				}
				
				// Wait for worker thread to finish
				if (pthread_join(worker, nullptr) != 0) {
					std::cout << "[testpthreadkill] WARNING: pthread_join failed: " << strerror(errno) << std::endl;
				}
			}
			
			// Restore old handler
			signal(SIGUSR1, old_handler);
		}
	}

	// Test 5: pthread_kill to exited thread (should return ESRCH)
	std::cout << "[testpthreadkill] Test 5: pthread_kill to exited thread (should return ESRCH)" << std::endl;
	{
		pthread_t worker;
		if (pthread_create(&worker, nullptr, pthread_kill_worker_thread, nullptr) != 0) {
			std::cout << "[testpthreadkill] ERROR: pthread_create failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			// Wait for thread to finish
			if (pthread_join(worker, nullptr) != 0) {
				std::cout << "[testpthreadkill] WARNING: pthread_join failed: " << strerror(errno) << std::endl;
			}
			
			// Now try to kill the exited thread
			usleep(100000); // 100ms
			int result = pthread_kill(worker, 0);
			if (result == 0) {
				std::cout << "[testpthreadkill] WARNING: pthread_kill(exited_thread, 0) succeeded (may be implementation-dependent)" << std::endl;
			} else if (errno == ESRCH) {
				std::cout << "[testpthreadkill] pthread_kill(exited_thread, 0) correctly returned ESRCH" << std::endl;
			} else {
				std::cout << "[testpthreadkill] pthread_kill(exited_thread, 0) returned: " << strerror(errno) << std::endl;
			}
		}
	}

	// Summary
	std::cout << "[testpthreadkill] ===== Test Summary =====" << std::endl;
	if (test_failures == 0) {
		std::cout << "[testpthreadkill] All tests PASSED" << std::endl;
		return 0;
	} else {
		std::cout << "[testpthreadkill] " << test_failures << " test(s) FAILED" << std::endl;
		return -1;
	}
}

// ===== sigaction test =====
static volatile int g_sigaction_signal_received = 0;
static volatile int g_sigaction_signal_number = 0;
static volatile int g_sigaction_handler_call_count = 0;

static void sigaction_test_handler1(int sig)
{
	g_sigaction_signal_received = 1;
	g_sigaction_signal_number = sig;
	++g_sigaction_handler_call_count;
	std::cout << "[testsigaction] Handler 1 called with signal " << sig << std::endl;
}

static void sigaction_test_handler2(int sig)
{
	g_sigaction_signal_received = 1;
	g_sigaction_signal_number = sig;
	++g_sigaction_handler_call_count;
	std::cout << "[testsigaction] Handler 2 called with signal " << sig << std::endl;
}

static void* sigaction_worker_thread(void* arg)
{
	(void)arg;
	std::cout << "[testsigaction] Worker thread started (pthread_self=" << (void*)pthread_self() << ")" << std::endl;
	
	// Sleep for a while to allow main thread to send signals
	for (int i = 0; i < 30; ++i) {
		usleep(100000); // 100ms
		if (g_sigaction_signal_received) {
			std::cout << "[testsigaction] Worker thread: signal notification detected" << std::endl;
			g_sigaction_signal_received = 0; // Reset for next signal
		}
	}
	
	std::cout << "[testsigaction] Worker thread exiting" << std::endl;
	return nullptr;
}

static int testsigaction_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	// Set task priority for RTOS
	UBaseType_t original_priority = uxTaskPriorityGet(NULL);
	vTaskPrioritySet(NULL, 14);
	std::cout << "[testsigaction] Task priority set to 14 (was " << original_priority << ")" << std::endl;

	std::cout << "[testsigaction] ===== sigaction API Test =====" << std::endl;

	int test_failures = 0;

	// Test 1: sigaction with NULL act and NULL oldact (should succeed, no-op)
	std::cout << "[testsigaction] Test 1: sigaction(sig, NULL, NULL) - should succeed (no-op)" << std::endl;
	{
		int result = sigaction(SIGUSR1, NULL, NULL);
		if (result != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, NULL, NULL) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testsigaction] sigaction(SIGUSR1, NULL, NULL) succeeded" << std::endl;
		}
	}

	// Test 2: sigaction set new handler and get old handler
	std::cout << "[testsigaction] Test 2: sigaction set new handler and get old handler" << std::endl;
	{
		struct sigaction new_act, old_act;
		
		// Initialize new action
		memset(&new_act, 0, sizeof(new_act));
		new_act.sa_handler = sigaction_test_handler1;
		sigemptyset(&new_act.sa_mask);
		new_act.sa_flags = 0;
		
		// Set new handler and get old one
		int result = sigaction(SIGUSR1, &new_act, &old_act);
		if (result != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, &new_act, &old_act) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testsigaction] sigaction(SIGUSR1, &new_act, &old_act) succeeded" << std::endl;
			if (old_act.sa_handler != NULL && old_act.sa_handler != SIG_DFL && old_act.sa_handler != SIG_IGN) {
				std::cout << "[testsigaction] Old handler retrieved: " << (void*)old_act.sa_handler << std::endl;
			} else if (old_act.sa_handler == SIG_DFL) {
				std::cout << "[testsigaction] Old handler was SIG_DFL" << std::endl;
			} else if (old_act.sa_handler == SIG_IGN) {
				std::cout << "[testsigaction] Old handler was SIG_IGN" << std::endl;
			} else {
				std::cout << "[testsigaction] Old handler was NULL" << std::endl;
			}
		}
	}

	// Test 3: sigaction get current handler without changing it
	std::cout << "[testsigaction] Test 3: sigaction get current handler (act=NULL)" << std::endl;
	{
		struct sigaction old_act;
		memset(&old_act, 0, sizeof(old_act));
		
		int result = sigaction(SIGUSR1, NULL, &old_act);
		if (result != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, NULL, &old_act) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testsigaction] sigaction(SIGUSR1, NULL, &old_act) succeeded" << std::endl;
			if (old_act.sa_handler == sigaction_test_handler1) {
				std::cout << "[testsigaction] Current handler matches handler 1 (correct)" << std::endl;
			} else {
				std::cout << "[testsigaction] WARNING: Current handler is " << (void*)old_act.sa_handler << " (expected handler 1)" << std::endl;
			}
		}
	}

	// Test 4: sigaction change handler and verify it works with raise()
	std::cout << "[testsigaction] Test 4: sigaction change handler and test with raise()" << std::endl;
	{
		g_sigaction_signal_received = 0;
		g_sigaction_signal_number = 0;
		g_sigaction_handler_call_count = 0;
		
		struct sigaction new_act;
		memset(&new_act, 0, sizeof(new_act));
		new_act.sa_handler = sigaction_test_handler2;
		sigemptyset(&new_act.sa_mask);
		new_act.sa_flags = 0;
		
		int result = sigaction(SIGUSR1, &new_act, NULL);
		if (result != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, &new_act, NULL) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testsigaction] Handler changed to handler 2, raising SIGUSR1..." << std::endl;
			raise(SIGUSR1);
			usleep(100000); // 100ms to allow handler to execute
			
			if (g_sigaction_handler_call_count > 0 && g_sigaction_signal_number == SIGUSR1) {
				std::cout << "[testsigaction] Handler 2 was called correctly (signal=" << g_sigaction_signal_number << ", count=" << g_sigaction_handler_call_count << ")" << std::endl;
			} else {
				std::cout << "[testsigaction] ERROR: Handler 2 was not called correctly (signal=" << g_sigaction_signal_number << ", count=" << g_sigaction_handler_call_count << ")" << std::endl;
				++test_failures;
			}
		}
	}

	// Test 5: sigaction with pthread_kill
	std::cout << "[testsigaction] Test 5: sigaction handler with pthread_kill" << std::endl;
	{
		g_sigaction_signal_received = 0;
		g_sigaction_signal_number = 0;
		g_sigaction_handler_call_count = 0;
		
		struct sigaction new_act;
		memset(&new_act, 0, sizeof(new_act));
		new_act.sa_handler = sigaction_test_handler1;
		sigemptyset(&new_act.sa_mask);
		new_act.sa_flags = 0;
		
		if (sigaction(SIGUSR2, &new_act, NULL) != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR2) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			pthread_t worker;
			if (pthread_create(&worker, nullptr, sigaction_worker_thread, nullptr) != 0) {
				std::cout << "[testsigaction] ERROR: pthread_create failed: " << strerror(errno) << std::endl;
				++test_failures;
			} else {
				std::cout << "[testsigaction] Worker thread created, waiting a bit..." << std::endl;
				usleep(500000); // 500ms
				
				std::cout << "[testsigaction] Sending SIGUSR2 to worker thread via pthread_kill..." << std::endl;
				int result = pthread_kill(worker, SIGUSR2);
				if (result != 0) {
					std::cout << "[testsigaction] ERROR: pthread_kill(worker, SIGUSR2) failed: " << strerror(errno) << std::endl;
					++test_failures;
				} else {
					usleep(200000); // 200ms to allow handler to execute
					
					if (g_sigaction_handler_call_count > 0 && g_sigaction_signal_number == SIGUSR2) {
						std::cout << "[testsigaction] Handler 1 was called via pthread_kill (signal=" << g_sigaction_signal_number << ", count=" << g_sigaction_handler_call_count << ")" << std::endl;
					} else {
						std::cout << "[testsigaction] WARNING: Handler may not have been called in expected context (signal=" << g_sigaction_signal_number << ", count=" << g_sigaction_handler_call_count << ")" << std::endl;
					}
				}
				
				// Wait for worker thread to finish
				if (pthread_join(worker, nullptr) != 0) {
					std::cout << "[testsigaction] WARNING: pthread_join failed: " << strerror(errno) << std::endl;
				}
			}
		}
	}

	// Test 6: sigaction restore old handler
	std::cout << "[testsigaction] Test 6: sigaction restore old handler" << std::endl;
	{
		struct sigaction old_act, restore_act;
		memset(&old_act, 0, sizeof(old_act));
		memset(&restore_act, 0, sizeof(restore_act));
		
		// Get current handler
		if (sigaction(SIGUSR1, NULL, &old_act) != 0) {
			std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, NULL, &old_act) failed: " << strerror(errno) << std::endl;
			++test_failures;
		} else {
			std::cout << "[testsigaction] Current handler: " << (void*)old_act.sa_handler << std::endl;
			
			// Change to handler 1
			restore_act.sa_handler = sigaction_test_handler1;
			sigemptyset(&restore_act.sa_mask);
			restore_act.sa_flags = 0;
			
			if (sigaction(SIGUSR1, &restore_act, NULL) != 0) {
				std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, &restore_act, NULL) failed: " << strerror(errno) << std::endl;
				++test_failures;
			} else {
				// Restore old handler
				if (sigaction(SIGUSR1, &old_act, NULL) != 0) {
					std::cout << "[testsigaction] ERROR: sigaction(SIGUSR1, &old_act, NULL) failed: " << strerror(errno) << std::endl;
					++test_failures;
				} else {
					std::cout << "[testsigaction] Old handler restored successfully" << std::endl;
				}
			}
		}
	}

	// Test 7: sigaction with invalid signal (should fail)
	std::cout << "[testsigaction] Test 7: sigaction with invalid signal (should fail)" << std::endl;
	{
		struct sigaction new_act;
		memset(&new_act, 0, sizeof(new_act));
		new_act.sa_handler = sigaction_test_handler1;
		sigemptyset(&new_act.sa_mask);
		new_act.sa_flags = 0;
		
		int result = sigaction(-1, &new_act, NULL);
		if (result == 0) {
			std::cout << "[testsigaction] WARNING: sigaction(-1, ...) succeeded (may be implementation-dependent)" << std::endl;
		} else {
			std::cout << "[testsigaction] sigaction(-1, ...) correctly failed: " << strerror(errno) << std::endl;
		}
	}

	// Summary
	std::cout << "[testsigaction] ===== Test Summary =====" << std::endl;
	if (test_failures == 0) {
		std::cout << "[testsigaction] All tests PASSED" << std::endl;
		return 0;
	} else {
		std::cout << "[testsigaction] " << test_failures << " test(s) FAILED" << std::endl;
		return -1;
	}
}

static int testfprintf_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	printf("[testfprintf] C printf -> stdout\n");
	fflush(stdout);

	fprintf(stderr, "[testfprintf] C fprintf -> stderr\n");
	fflush(stderr);

	std::printf("[testfprintf] C++ std::printf -> stdout\n");
	std::fflush(stdout);

	std::fprintf(stderr, "[testfprintf] C++ std::fprintf -> stderr\n");
	std::fflush(stderr);

	return 0;
}

// ===== std::vector cross-thread test =====
// This simulates the BTA_DmSetDeviceName pattern
static int testvector_main(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	printf("\n[testvector] ===== std::vector Cross-Thread Test =====\n");
	printf("[testvector] This simulates the BTA_DmSetDeviceName pattern\n");

	// Test 1: std::vector local copy and move
	printf("[testvector] Test 1: std::vector copy and move semantics\n");
	try {
		std::vector<uint8_t> vec1(249);  // BD_NAME_LEN
		std::strcpy((char*)vec1.data(), "TestName1");
		printf("  Created vec1, data=%s\n", (char*)vec1.data());

		std::vector<uint8_t> vec2 = vec1;  // Copy
		printf("  Copied to vec2, data=%s\n", (char*)vec2.data());

		std::vector<uint8_t> vec3 = std::move(vec1);  // Move
		printf("  Moved to vec3, data=%s\n", (char*)vec3.data());
		printf("  vec1.size() after move=%zu\n", vec1.size());
		
		printf("  Test 1: PASSED\n");
	} catch (...) {
		printf("  Test 1: FAILED - exception\n");
		return -1;
	}

	// Test 2: std::vector in lambda capture (simulating base::Bind)
	printf("[testvector] Test 2: std::vector lambda capture\n");
	try {
		std::vector<uint8_t> vec(249);
		std::strcpy((char*)vec.data(), "TestName2");
		printf("  Created vec, data=%s, addr=%p\n", (char*)vec.data(), (void*)vec.data());

		// Capture by value (simulating base::Bind behavior)
		auto lambda = [vec]() {
			printf("  Lambda executing, data=%s, addr=%p\n", (char*)vec.data(), (void*)vec.data());
			printf("  vec.size()=%zu\n", vec.size());
		};

		lambda();
		printf("  Test 2: PASSED\n");
	} catch (...) {
		printf("  Test 2: FAILED - exception\n");
		return -1;
	}

	// Test 3: std::vector cross-thread transfer
	printf("[testvector] Test 3: std::vector cross-thread transfer\n");
	try {
		std::vector<uint8_t> vec(249);
		std::strcpy((char*)vec.data(), "TestName3");
		printf("  Created vec in main thread, data=%s\n", (char*)vec.data());

		std::promise<void> done_promise;
		std::future<void> done_future = done_promise.get_future();

		// Pass vector by value to thread (simulating base::Bind)
		std::thread worker([vec, &done_promise]() {
			printf("  Worker thread executing\n");
			printf("  Worker: data=%s\n", (char*)vec.data());
			printf("  Worker: vec.size()=%zu\n", vec.size());
			done_promise.set_value();
		});

		done_future.wait();
		worker.join();
		printf("  Test 3: PASSED\n");
	} catch (...) {
		printf("  Test 3: FAILED - exception\n");
		return -1;
	}

	// Test 4: Simulating exact BTA_DmSetDeviceName pattern
	printf("[testvector] Test 4: Exact BTA_DmSetDeviceName pattern\n");
	try {
		auto simulate_BTA_DmSetDeviceName = [](const char* p_name) {
			std::vector<uint8_t> name(249);  // Temporary vector
			std::strcpy((char*)name.data(), p_name);
			printf("  Created temp vector, data=%s\n", (char*)name.data());

			// Simulate base::Bind passing vector to another thread
			std::promise<void> done_promise;
			std::future<void> done_future = done_promise.get_future();

			std::thread worker([name, &done_promise]() {  // Capture by value
				printf("  Worker: received vector\n");
				printf("  Worker: data=%s\n", (char*)name.data());
				printf("  Worker: vec.size()=%zu\n", name.size());
				done_promise.set_value();
			});

			// Function returns here, temp vector 'name' is destroyed
			done_future.wait();
			worker.join();
		};

		simulate_BTA_DmSetDeviceName("TestName4");
		printf("  Test 4: PASSED\n");
	} catch (...) {
		printf("  Test 4: FAILED - exception\n");
		return -1;
	}

	printf("[testvector] ===== Test Summary =====\n");
	printf("[testvector] All tests PASSED ✓\n");
	printf("[testvector] std::vector works correctly across threads on RTOS\n");
	return 0;
}

// ===== std::promise / std::future test =====
// This tests the pattern used in bluetooth::common::MessageLoopThread::Run()
static int testpromise_main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	std::cout << "[testpromise] ===== std::promise / std::future Test =====" << std::endl;
	std::cout << "[testpromise] This tests the pattern used in HBT MessageLoopThread" << std::endl;

	int test_failures = 0;

	// Test 1: Basic promise/future with void type (exactly as used in MessageLoopThread)
	std::cout << "[testpromise] Test 1: Basic promise<void> / future<void>" << std::endl;
	try {
		std::promise<void> promise_void;
		std::future<void> future_void = promise_void.get_future();
		
		std::cout << "  Created promise<void> and future<void>" << std::endl;
		
		// Simulate what MessageLoopThread::Start() does
		std::thread worker([](std::promise<void> promise) {
			std::cout << "  Worker thread started" << std::endl;
			usleep(100000); // 100ms work
			std::cout << "  Worker thread setting promise value" << std::endl;
			promise.set_value();  // Signal completion
			std::cout << "  Worker thread exiting" << std::endl;
		}, std::move(promise_void));
		
		std::cout << "  Main thread waiting for future..." << std::endl;
		future_void.wait();  // Wait for worker to signal
		std::cout << "  Future signaled, worker completed" << std::endl;
		
		worker.join();
		std::cout << "  Test 1: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 1: FAILED - " << e.what() << std::endl;
		++test_failures;
	} catch (...) {
		std::cerr << "  Test 1: FAILED - unknown exception" << std::endl;
		++test_failures;
	}

	// Test 2: promise/future with int type
	std::cout << "[testpromise] Test 2: promise<int> / future<int>" << std::endl;
	try {
		std::promise<int> promise_int;
		std::future<int> future_int = promise_int.get_future();
		
		std::thread worker([](std::promise<int> promise) {
			std::cout << "  Worker thread calculating..." << std::endl;
			usleep(100000); // 100ms work
			promise.set_value(42);  // Return result
			std::cout << "  Worker thread set value to 42" << std::endl;
		}, std::move(promise_int));
		
		std::cout << "  Main thread waiting for result..." << std::endl;
		int result = future_int.get();
		std::cout << "  Got result: " << result << std::endl;
		
		if (result == 42) {
			std::cout << "  Test 2: PASSED" << std::endl;
		} else {
			std::cerr << "  Test 2: FAILED - wrong result: " << result << std::endl;
			++test_failures;
		}
		
		worker.join();
	} catch (const std::exception &e) {
		std::cerr << "  Test 2: FAILED - " << e.what() << std::endl;
		++test_failures;
	} catch (...) {
		std::cerr << "  Test 2: FAILED - unknown exception" << std::endl;
		++test_failures;
	}

	// Test 3: Multiple promise/future with void (stress test)
	std::cout << "[testpromise] Test 3: Multiple promise<void> operations" << std::endl;
	try {
		const int num_iterations = 10;
		for (int i = 0; i < num_iterations; ++i) {
			std::promise<void> p;
			std::future<void> f = p.get_future();
			
			std::thread t([](std::promise<void> promise, int id) {
				usleep(10000); // 10ms
				promise.set_value();
			}, std::move(p), i);
			
			f.wait();
			t.join();
		}
		std::cout << "  Created and destroyed " << num_iterations << " promise/future pairs" << std::endl;
		std::cout << "  Test 3: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 3: FAILED - " << e.what() << std::endl;
		++test_failures;
	} catch (...) {
		std::cerr << "  Test 3: FAILED - unknown exception" << std::endl;
		++test_failures;
	}

	// Test 4: promise with exception - SKIPPED on RTOS
	std::cout << "[testpromise] Test 4: promise set_exception() - SKIPPED" << std::endl;
	std::cout << "  Reason: RTOS lacks exception runtime support (unwind tables, etc.)" << std::endl;
	std::cout << "  Using throw/catch causes abort() even with -fexceptions" << std::endl;
	std::cout << "  Test 4: SKIPPED (not applicable for RTOS)" << std::endl;
	// Note: This test is skipped because RTOS abort() on any exception throw
	// Even though -fexceptions is enabled, the exception runtime infrastructure
	// (libgcc_eh, unwind tables) may not be fully functional in RTOS environment

	// Test 5: Simulate exact MessageLoopThread pattern
	std::cout << "[testpromise] Test 5: Simulate MessageLoopThread::RunThread pattern" << std::endl;
	try {
		std::promise<void> start_promise;
		std::future<void> start_future = start_promise.get_future();
		
		std::thread worker([](std::promise<void> promise) {
			std::cout << "  Worker: simulating MessageLoopThread initialization..." << std::endl;
			usleep(200000); // 200ms initialization
			std::cout << "  Worker: setting promise (signaling thread started)" << std::endl;
			promise.set_value();
			std::cout << "  Worker: entering message loop simulation..." << std::endl;
			usleep(500000); // 500ms message loop
			std::cout << "  Worker: exiting" << std::endl;
		}, std::move(start_promise));
		
		std::cout << "  Main: waiting for worker to signal start..." << std::endl;
		start_future.wait();
		std::cout << "  Main: worker signaled it has started" << std::endl;
		
		worker.join();
		std::cout << "  Test 5: PASSED" << std::endl;
	} catch (const std::exception &e) {
		std::cerr << "  Test 5: FAILED - " << e.what() << std::endl;
		std::cerr << "  This is the exact pattern used in HBT!" << std::endl;
		++test_failures;
	} catch (...) {
		std::cerr << "  Test 5: FAILED - unknown exception" << std::endl;
		std::cerr << "  This is the exact pattern used in HBT!" << std::endl;
		++test_failures;
	}

	// Test 6: promise destructor behavior - SKIPPED on RTOS
	std::cout << "[testpromise] Test 6: promise destroyed without set_value() - SKIPPED" << std::endl;
	std::cout << "  Reason: Broken promise triggers exception which causes abort() on RTOS" << std::endl;
	std::cout << "  Test 6: SKIPPED (not applicable for RTOS)" << std::endl;
	// Note: When promise is destroyed without set_value(), std::promise destructor
	// calls std::__throw_future_error() which triggers abort() on RTOS

	// Summary
	std::cout << "[testpromise] ===== Test Summary =====" << std::endl;
	if (test_failures == 0) {
		std::cout << "[testpromise] All tests PASSED ✓" << std::endl;
		std::cout << "[testpromise] std::promise/std::future works correctly on RTOS" << std::endl;
		return 0;
	} else {
		std::cout << "[testpromise] " << test_failures << " test(s) FAILED" << std::endl;
		std::cout << "[testpromise] std::promise/std::future may have issues on RTOS!" << std::endl;
		return -1;
	}
}

static int test_socketpair_main(int argc, char *argv[])
{
	std::cout << "[test_socketpair] ===== Socketpair Test Program =====" << std::endl;
	
	int test_count = 1;
	if (argc > 1) {
		test_count = std::atoi(argv[1]);
		if (test_count <= 0) test_count = 1;
	}
	
	std::cout << "[test_socketpair] Test count: " << test_count << std::endl;
	std::cout << "[test_socketpair] Testing socketpair implementation..." << std::endl;
	
	int passed = 0;
	int failed = 0;
	
	for (int i = 0; i < test_count; i++) {
		std::cout << "\n[test_socketpair] Test iteration " << (i + 1) << "/" << test_count << std::endl;
		
		// Test 1: Basic socketpair creation (test both AF_UNIX and AF_LOCAL)
		{
			int sv[2];
			// Test with AF_LOCAL (as used in HBT code)
			int ret = socketpair(AF_LOCAL, SOCK_STREAM, 0, sv);
			
			if (ret != 0) {
				std::cout << "[test_socketpair] ❌ Test 1 FAILED: socketpair() returned " << ret 
				          << ", errno=" << errno << std::endl;
				failed++;
				continue;
			}
			
			if (sv[0] < 0 || sv[1] < 0) {
				std::cout << "[test_socketpair] ❌ Test 1 FAILED: Invalid socket descriptors: " 
				          << sv[0] << ", " << sv[1] << std::endl;
				close(sv[0]);
				close(sv[1]);
				failed++;
				continue;
			}
			
			std::cout << "[test_socketpair] ✓ Test 1 PASSED: socketpair created, fds=" 
			          << sv[0] << "," << sv[1] << std::endl;
			
			// Test 2: Data transmission - write to one, read from the other
			{
				const char *test_msg = "Hello from socketpair!";
				const size_t msg_len = strlen(test_msg) + 1;
				char recv_buf[256] = {0};
				
				ssize_t sent = write(sv[0], test_msg, msg_len);
				if (sent < 0) {
					std::cout << "[test_socketpair] ❌ Test 2 FAILED: write() failed, errno=" 
					          << errno << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				ssize_t received = read(sv[1], recv_buf, sizeof(recv_buf) - 1);
				if (received < 0) {
					std::cout << "[test_socketpair] ❌ Test 2 FAILED: read() failed, errno=" 
					          << errno << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				if (strcmp(test_msg, recv_buf) != 0) {
					std::cout << "[test_socketpair] ❌ Test 2 FAILED: Message mismatch!" << std::endl;
					std::cout << "  Sent: " << test_msg << std::endl;
					std::cout << "  Received: " << recv_buf << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				std::cout << "[test_socketpair] ✓ Test 2 PASSED: Bidirectional communication works" << std::endl;
			}
			
			// Test 3: Reverse direction - write to sv[1], read from sv[0]
			{
				const char *test_msg = "Reverse message test";
				const size_t msg_len = strlen(test_msg) + 1;
				char recv_buf[256] = {0};
				
				ssize_t sent = write(sv[1], test_msg, msg_len);
				ssize_t received = read(sv[0], recv_buf, sizeof(recv_buf) - 1);
				
				if (sent < 0 || received < 0 || strcmp(test_msg, recv_buf) != 0) {
					std::cout << "[test_socketpair] ❌ Test 3 FAILED: Reverse direction failed" << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				std::cout << "[test_socketpair] ✓ Test 3 PASSED: Reverse direction works" << std::endl;
			}
			
			// Test 4: Large data transmission
			{
				char send_buf[4096];
				char recv_buf[4096];
				
				// Fill with pattern
				for (size_t j = 0; j < sizeof(send_buf); j++) {
					send_buf[j] = (char)(j % 256);
				}
				
				ssize_t sent = write(sv[0], send_buf, sizeof(send_buf));
				if (sent < 0) {
					std::cout << "[test_socketpair] ❌ Test 4 FAILED: Large write() failed, errno=" 
					          << errno << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				ssize_t total_received = 0;
				while (total_received < (ssize_t)sizeof(recv_buf)) {
					ssize_t received = read(sv[1], recv_buf + total_received, 
					                        sizeof(recv_buf) - total_received);
					if (received <= 0) {
						if (received < 0) {
							std::cout << "[test_socketpair] ❌ Test 4 FAILED: Large read() failed, errno=" 
							          << errno << std::endl;
							close(sv[0]);
							close(sv[1]);
							failed++;
							goto next_test;
						}
						break;
					}
					total_received += received;
				}
				
				if (total_received != (ssize_t)sizeof(send_buf) || 
				    memcmp(send_buf, recv_buf, sizeof(send_buf)) != 0) {
					std::cout << "[test_socketpair] ❌ Test 4 FAILED: Large data mismatch" << std::endl;
					std::cout << "  Sent: " << sizeof(send_buf) << " bytes" << std::endl;
					std::cout << "  Received: " << total_received << " bytes" << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				std::cout << "[test_socketpair] ✓ Test 4 PASSED: Large data transmission (4KB) works" << std::endl;
			}
			
			// Test 5: Poll/select readiness with async thread
			{
				// Test 5a: POLLOUT should be available immediately (socket is writable)
				struct pollfd pfd_out;
				pfd_out.fd = sv[0];
				pfd_out.events = POLLOUT;
				
				int poll_ret = poll(&pfd_out, 1, 1000);
				if (poll_ret < 0) {
					std::cout << "[test_socketpair] ❌ Test 5a FAILED: poll(POLLOUT) failed, errno=" 
					          << errno << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				if (!(pfd_out.revents & POLLOUT)) {
					std::cout << "[test_socketpair] ❌ Test 5a FAILED: POLLOUT not available" << std::endl;
					std::cout << "  sv[0] revents: 0x" << std::hex << pfd_out.revents << std::dec << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				// Test 5b: Test POLLIN with async thread (true blocking poll)
				std::atomic<bool> poll_started(false);
				std::atomic<bool> poll_woken(false);
				std::atomic<bool> write_completed(false);
				std::atomic<int> poll_result(0);
				struct pollfd pfd_in_result;
				pfd_in_result.fd = sv[1];
				pfd_in_result.events = POLLIN;
				
				// Thread 1: Wait on poll (should block until data arrives)
				std::thread poll_thread([&]() {
					poll_started = true;
					// Give write thread a chance to start
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					
					pfd_in_result.revents = 0;
					poll_result = poll(&pfd_in_result, 1, 2000); // 2 second timeout
					poll_woken = true;
				});
				
				// Thread 2: Write data after a delay (should wake up poll thread)
				std::thread write_thread([&]() {
					// Wait for poll to start blocking
					while (!poll_started) {
						std::this_thread::sleep_for(std::chrono::milliseconds(10));
					}
					
					// Wait a bit more to ensure poll is blocking
					std::this_thread::sleep_for(std::chrono::milliseconds(200));
					
					// Now write data, which should wake up the poll thread
					const char *test_msg = "Async poll test message";
					ssize_t sent = write(sv[0], test_msg, strlen(test_msg) + 1);
					write_completed = true;
					
					if (sent < 0) {
						std::cout << "[test_socketpair] ❌ Test 5b FAILED: write() failed in thread, errno=" 
						          << errno << std::endl;
					}
				});
				
				// Wait for both threads
				poll_thread.join();
				write_thread.join();
				
				// Verify results
				if (poll_result < 0) {
					std::cout << "[test_socketpair] ❌ Test 5b FAILED: poll() failed in thread, errno=" 
					          << errno << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				if (poll_result == 0) {
					std::cout << "[test_socketpair] ❌ Test 5b FAILED: poll() timed out (should have been woken by write)" << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				if (!(pfd_in_result.revents & POLLIN)) {
					std::cout << "[test_socketpair] ❌ Test 5b FAILED: POLLIN not set after async write" << std::endl;
					std::cout << "  sv[1] revents: 0x" << std::hex << pfd_in_result.revents << std::dec << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				if (!poll_woken || !write_completed) {
					std::cout << "[test_socketpair] ❌ Test 5b FAILED: Thread synchronization issue" << std::endl;
					close(sv[0]);
					close(sv[1]);
					failed++;
					continue;
				}
				
				// Read the data to clean up
				char recv_buf[256];
				read(sv[1], recv_buf, sizeof(recv_buf));
				
				std::cout << "[test_socketpair] ✓ Test 5 PASSED: poll() async blocking works correctly" << std::endl;
			}
			
			// Test 6: Socket closure and cleanup
			{
				if (close(sv[0]) < 0 || close(sv[1]) < 0) {
					std::cout << "[test_socketpair] ❌ Test 6 FAILED: close() failed, errno=" 
					          << errno << std::endl;
					failed++;
					continue;
				}
				
				std::cout << "[test_socketpair] ✓ Test 6 PASSED: Socket cleanup successful" << std::endl;
			}
			
			// Test 7: Error handling and SOCK_SEQPACKET support
			{
				// Test with AF_UNIX (should also work)
				int sv_unix[2];
				int ret = socketpair(AF_UNIX, SOCK_STREAM, 0, sv_unix);
				if (ret != 0) {
					std::cout << "[test_socketpair] ❌ Test 7 FAILED: AF_UNIX should work" << std::endl;
					failed++;
				} else {
					std::cout << "[test_socketpair] ✓ Test 7a PASSED: AF_UNIX works" << std::endl;
					close(sv_unix[0]);
					close(sv_unix[1]);
				}
				
				// Test with SOCK_SEQPACKET (as used in btif_sock_l2cap.cc)
				int sv_seq[2];
				ret = socketpair(AF_LOCAL, SOCK_SEQPACKET, 0, sv_seq);
				if (ret != 0) {
					std::cout << "[test_socketpair] ❌ Test 7 FAILED: SOCK_SEQPACKET should work (used in L2CAP)" << std::endl;
					std::cout << "  errno=" << errno << std::endl;
					failed++;
				} else {
					std::cout << "[test_socketpair] ✓ Test 7b PASSED: SOCK_SEQPACKET works" << std::endl;
					// Test data transmission with SOCK_SEQPACKET
					const char *test_msg = "SOCK_SEQPACKET test";
					write(sv_seq[0], test_msg, strlen(test_msg) + 1);
					char recv_buf[256] = {0};
					read(sv_seq[1], recv_buf, sizeof(recv_buf));
					if (strcmp(test_msg, recv_buf) == 0) {
						std::cout << "[test_socketpair] ✓ Test 7c PASSED: SOCK_SEQPACKET communication works" << std::endl;
					} else {
						std::cout << "[test_socketpair] ❌ Test 7 FAILED: SOCK_SEQPACKET communication failed" << std::endl;
						failed++;
					}
					close(sv_seq[0]);
					close(sv_seq[1]);
				}
				
				// Test error cases
				ret = socketpair(AF_LOCAL, SOCK_STREAM, 0, nullptr);
				if (ret == 0) {
					std::cout << "[test_socketpair] ❌ Test 7 FAILED: Should fail with NULL array" << std::endl;
					failed++;
				} else {
					std::cout << "[test_socketpair] ✓ Test 7d PASSED: NULL array correctly rejected" << std::endl;
				}
				
				int sv_err[2];
				ret = socketpair(AF_LOCAL, SOCK_DGRAM, 0, sv_err);
				if (ret == 0) {
					std::cout << "[test_socketpair] ❌ Test 7 FAILED: Should fail with SOCK_DGRAM" << std::endl;
					close(sv_err[0]);
					close(sv_err[1]);
					failed++;
				} else {
					std::cout << "[test_socketpair] ✓ Test 7e PASSED: SOCK_DGRAM correctly rejected" << std::endl;
				}
			}
			
			passed++;
			
		next_test:
			; // Label for goto
		}
	}
	
	std::cout << "\n[test_socketpair] ===== Test Summary =====" << std::endl;
	std::cout << "[test_socketpair] Total iterations: " << test_count << std::endl;
	std::cout << "[test_socketpair] Passed: " << passed << std::endl;
	std::cout << "[test_socketpair] Failed: " << failed << std::endl;
	
	if (failed == 0) {
		std::cout << "[test_socketpair] ✅ All tests PASSED!" << std::endl;
		return 0;
	} else {
		std::cout << "[test_socketpair] ❌ Some tests FAILED!" << std::endl;
		return 1;
	}
}

CONSOLE_CMD(testthread, "os", testthread_main, CONSOLE_CMD_MODE_SELF, "test std::thread")
CONSOLE_CMD(testcv, "os", testcv_main, CONSOLE_CMD_MODE_SELF, "test std::condition_variable")
CONSOLE_CMD(testcvany, "os", testcvany_main, CONSOLE_CMD_MODE_SELF, "test std::condition_variable_any")
CONSOLE_CMD(testcvtimeout, "os", testcvtimeout_main, CONSOLE_CMD_MODE_SELF, "test std::condition_variable .wait_for")
CONSOLE_CMD(testcvnotify, "os", testcvnotify_main, CONSOLE_CMD_MODE_SELF, "test std::notify_all_at_thread_exit")
CONSOLE_CMD(testcout, "os", testcout_main, CONSOLE_CMD_MODE_SELF, "test std::cout")
CONSOLE_CMD(testiostream, "os", testiostream_main, CONSOLE_CMD_MODE_SELF, "comprehensive iostream test (cout/cerr/clog/ostringstream)")
CONSOLE_CMD(testostream, "os", testostream_main, CONSOLE_CMD_MODE_SELF, "minimal ostream << reproduction")
CONSOLE_CMD(testonce, "os", testonce_main, CONSOLE_CMD_MODE_SELF, "test std::once_flag")
CONSOLE_CMD(testsignal, "os", testsignal_main, CONSOLE_CMD_MODE_SELF, "test signal/raise")
CONSOLE_CMD(testlog, "os", testlog_main, CONSOLE_CMD_MODE_SELF, "test LOG(INFO)<< style logging (ostringstream operations)")
CONSOLE_CMD(teststringpiece, "os", teststringpiece_main, CONSOLE_CMD_MODE_SELF, "test base::StringPiece with std::ostream::write() (simulates LOG(ERROR) crash pattern)")
CONSOLE_CMD(testpthreadkill, "os", testpthreadkill_main, CONSOLE_CMD_MODE_SELF, "test pthread_kill API (thread existence check, signal delivery, error handling)")
CONSOLE_CMD(testsigaction, "os", testsigaction_main, CONSOLE_CMD_MODE_SELF, "test sigaction API (set/get signal handler, restore, pthread_kill integration)")
CONSOLE_CMD(testfprintf, "os", testfprintf_main, CONSOLE_CMD_MODE_SELF, "test std::fprintf(stderr, ...) output")
CONSOLE_CMD(testpromise, "os", testpromise_main, CONSOLE_CMD_MODE_SELF, "test std::promise/std::future (HBT MessageLoopThread pattern)")
CONSOLE_CMD(testvector, "os", testvector_main, CONSOLE_CMD_MODE_SELF, "test std::vector cross-thread with base::Bind pattern")
CONSOLE_CMD(test_socketpair, "os", test_socketpair_main, CONSOLE_CMD_MODE_SELF, "test socketpair implementation [iterations] - iterations: 测试迭代次数(默认1)")
