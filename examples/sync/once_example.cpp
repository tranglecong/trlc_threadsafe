#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include "trlc/threadsafe/sync/once.hpp"

using namespace trlc::threadsafe::sync;
using namespace std::chrono_literals;

// Example 1: Lazy database initialization
class Database
{
  public:
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    static Database& getInstance()
    {
        static Once init_once;
        static std::unique_ptr<Database> instance;

        init_once.call([] {
            std::cout << "Database: Initializing (expensive operation)...\n";
            std::this_thread::sleep_for(500ms);
            instance = std::unique_ptr<Database>(new Database());
            std::cout << "Database: Initialized!\n";
        });

        return *instance;
    }

    void query(const std::string& sql)
    {
        std::cout << "Database: Executing query: " << sql << "\n";
    }

  private:
    Database() = default;
};

void example_lazy_initialization()
{
    std::cout << "=== Example 1: Lazy Database Initialization ===\n";

    // Multiple threads access database
    std::vector<std::thread> threads;
    for (int i = 0; i < 5; ++i) {
        threads.emplace_back([i] {
            std::cout << "Thread " << i << ": Getting database instance...\n";
            Database& db = Database::getInstance();
            db.query("SELECT * FROM users WHERE id = " + std::to_string(i));
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "Only ONE thread initialized the database!\n\n";
}

// Example 2: Configuration loading
class Config
{
  public:
    static void load()
    {
        static Once load_once;

        load_once.call([] {
            std::cout << "Config: Loading configuration file...\n";
            std::this_thread::sleep_for(200ms);
            std::cout << "Config: Loaded successfully!\n";
        });
    }

    static bool isLoaded()
    {
        static Once load_once;
        return load_once.isCalled();
    }
};

void example_config_loading()
{
    std::cout << "=== Example 2: Configuration Loading ===\n";

    std::cout << "Is config loaded? " << (Config::isLoaded() ? "Yes" : "No") << "\n";

    // Multiple threads try to load config
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([i] {
            std::cout << "Thread " << i << ": Loading config...\n";
            Config::load();
            std::cout << "Thread " << i << ": Config ready\n";
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "Is config loaded? " << (Config::isLoaded() ? "Yes" : "No") << "\n\n";
}

// Example 3: Exception-safe initialization with retry
class ResourceManager
{
  public:
    static void initialize(int fail_until_attempt)
    {
        static Once init_once;
        static int attempt = 0;

        init_once.call([fail_until_attempt] {
            ++attempt;
            std::cout << "ResourceManager: Initialization attempt " << attempt << "\n";

            if (attempt < fail_until_attempt) {
                std::cout << "ResourceManager: Initialization failed!\n";
                throw std::runtime_error("Initialization failed");
            }

            std::cout << "ResourceManager: Initialized successfully!\n";
        });
    }

    static void reset()
    {
        // For demo purposes only - not thread-safe!
    }
};

void example_exception_retry()
{
    std::cout << "=== Example 3: Exception-Safe Initialization ===\n";

    // Simulate initialization that fails twice, succeeds on third attempt
    for (int attempt = 1; attempt <= 4; ++attempt) {
        try {
            std::cout << "Attempt " << attempt << ": Calling initialize...\n";
            ResourceManager::initialize(3);  // Fail until attempt 3
            std::cout << "Attempt " << attempt << ": Success!\n";
            break;
        } catch (const std::exception& e) {
            std::cout << "Attempt " << attempt << ": Caught exception: " << e.what() << "\n";
        }
    }

    std::cout << "\n";
}

// Example 4: Singleton pattern
template<typename T>
class Singleton
{
  public:
    static T& getInstance()
    {
        static Once init_once;
        static std::unique_ptr<T> instance;

        init_once.call([] {
            std::cout << "Singleton<" << typeid(T).name() << ">: Creating instance\n";
            instance = std::make_unique<T>();
        });

        return *instance;
    }

    Singleton(const Singleton&) = delete;
    Singleton& operator=(const Singleton&) = delete;

  protected:
    Singleton() = default;
};

class Logger : public Singleton<Logger>
{
  public:
    void log(const std::string& message) { std::cout << "[LOG] " << message << "\n"; }
};

void example_singleton_pattern()
{
    std::cout << "=== Example 4: Singleton Pattern ===\n";

    std::vector<std::thread> threads;
    for (int i = 0; i < 5; ++i) {
        threads.emplace_back(
            [i] { Logger::getInstance().log("Message from thread " + std::to_string(i)); });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "\n";
}

// Example 5: One-time setup for test fixtures
class TestFixture
{
  public:
    static void setupOnce()
    {
        static Once setup_once;

        setup_once.call([] {
            std::cout << "TestFixture: Setting up test environment...\n";
            std::this_thread::sleep_for(300ms);
            std::cout << "TestFixture: - Creating test database\n";
            std::cout << "TestFixture: - Loading test data\n";
            std::cout << "TestFixture: - Initializing test server\n";
            std::cout << "TestFixture: Setup complete!\n";
        });
    }

    void runTest(const std::string& name)
    {
        setupOnce();
        std::cout << "Running test: " << name << "\n";
    }
};

void example_test_fixture()
{
    std::cout << "=== Example 5: Test Fixture Setup ===\n";

    TestFixture fixture;

    // Multiple tests share the same setup
    std::vector<std::thread> tests;
    for (int i = 0; i < 4; ++i) {
        tests.emplace_back([&, i] { fixture.runTest("test_case_" + std::to_string(i)); });
    }

    for (auto& t : tests) {
        t.join();
    }

    std::cout << "All tests completed (setup ran only once)!\n\n";
}

// Example 6: Concurrent calls demonstration
void example_concurrent_calls()
{
    std::cout << "=== Example 6: Concurrent Calls ===\n";

    Once once;
    std::atomic<int> execution_count{0};
    std::atomic<int> thread_that_executed{-1};

    constexpr int kThreads = 10;
    std::vector<std::thread> threads;

    for (int i = 0; i < kThreads; ++i) {
        threads.emplace_back([&, id = i] {
            std::cout << "Thread " << id << ": Calling once.call()...\n";

            once.call([&] {
                execution_count.fetch_add(1);
                thread_that_executed.store(id);
                std::cout << ">>> Thread " << id << ": EXECUTING THE FUNCTION <<<\n";
                std::this_thread::sleep_for(100ms);
            });

            std::cout << "Thread " << id << ": Returned from once.call()\n";
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    std::cout << "\nExecution count: " << execution_count.load() << " (expected: 1)\n";
    std::cout << "Thread that executed: " << thread_that_executed.load() << "\n\n";
}

int main()
{
    std::cout << "TRLC-ThreadSafe Once Examples\n";
    std::cout << "==============================\n\n";

    example_lazy_initialization();
    example_config_loading();
    example_exception_retry();
    example_singleton_pattern();
    example_test_fixture();
    example_concurrent_calls();

    std::cout << "All examples completed!\n";
    return 0;
}
