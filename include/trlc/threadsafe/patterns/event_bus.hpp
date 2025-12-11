#pragma once

#include <trlc/threadsafe/exec/thread_pool.hpp>
#include <trlc/threadsafe/sync/guarded.hpp>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace trlc::threadsafe::patterns
{

// ============================================================================
// Execution Policy Interface (Type Erasure)
// ============================================================================

/**
 * @brief Abstract interface for execution policies.
 *
 * Type-erased interface allows EventBus to store any execution policy
 * without template complexity. Enables runtime policy selection and
 * eliminates tuple initialization issues with non-copyable types.
 */
class IExecutionPolicy
{
  public:
    virtual ~IExecutionPolicy() = default;
    IExecutionPolicy() = default;
    IExecutionPolicy(const IExecutionPolicy&) = delete;
    IExecutionPolicy& operator=(const IExecutionPolicy&) = delete;
    IExecutionPolicy(IExecutionPolicy&&) = delete;
    IExecutionPolicy& operator=(IExecutionPolicy&&) = delete;

    /**
     * @brief Execute handler function.
     * @param handler Type-erased handler function
     *
     * Concrete policies determine execution strategy (inline, thread pool, etc.).
     */
    virtual void execute(std::function<void()> handler) const = 0;
};

// ============================================================================
// Concrete Execution Policies
// ============================================================================

/**
 * @brief Policy for synchronous (inline) event handler execution.
 *
 * Handlers execute immediately on the publishing thread.
 * Best for: Low-latency, lightweight handlers (<10μs).
 *
 * Performance: <1μs latency, ~1M events/s throughput
 */
class InlineExecutionPolicy final : public IExecutionPolicy
{
  public:
    /**
     * @brief Execute handler immediately on current thread.
     * @param handler Handler function to invoke
     */
    void execute(std::function<void()> handler) const override
    {
        try {
            handler();
        } catch (...) {
            // Swallow exceptions to prevent one subscriber from affecting others
        }
    }
};

/**
 * @brief Policy for asynchronous execution via ThreadPool.
 *
 * Handlers submitted as tasks to thread pool for concurrent execution.
 * Best for: CPU-intensive handlers (>100μs), high concurrency, I/O-bound operations.
 *
 * Performance: ~100μs latency, ~100K events/s throughput
 *
 * @note Event must be copyable or movable as it's captured by task closure.
 * @note Handlers may execute in parallel and out of order.
 */
class ThreadPoolExecutionPolicy final : public IExecutionPolicy
{
  public:
    /**
     * @brief Construct policy with thread pool.
     * @param pool Shared thread pool for async handler execution
     */
    explicit ThreadPoolExecutionPolicy(std::shared_ptr<exec::ThreadPool> pool)
        : _pool(std::move(pool))
    {
    }

    /**
     * @brief Submit handler execution as task to thread pool.
     * @param handler Handler function to invoke
     */
    void execute(std::function<void()> handler) const override
    {
        _pool->submit([h = std::move(handler)]() mutable {
            try {
                h();
            } catch (...) {
                // Swallow exceptions
            }
        });
    }

  private:
    std::shared_ptr<exec::ThreadPool> _pool;
};

// Forward declarations
template<typename Event>
class EventSubscribers;

template<typename... Events>
class EventBus;

// ============================================================================
// SubscriptionHandle - RAII-based subscription lifecycle management
// ============================================================================

/**
 * @brief RAII handle for managing event subscriptions.
 *
 * Provides methods to check validity and cancel subscriptions.
 * Automatically unsubscribes when destroyed if still active.
 *
 * Thread-safe: Can be accessed from multiple threads concurrently.
 */
class SubscriptionHandle
{
  private:
    // Manager interface for unsubscription
    struct IManager {
        virtual ~IManager() = default;
        IManager() = default;
        IManager(const IManager&) = delete;
        IManager& operator=(const IManager&) = delete;
        IManager(IManager&&) = delete;
        IManager& operator=(IManager&&) = delete;

        virtual void unsubscribe(size_t event_index, size_t id) = 0;
    };

    std::weak_ptr<IManager> _manager;
    size_t _id = 0;
    size_t _event_index = 0;

    template<typename Event>
    friend class EventSubscribers;

    template<typename... Events>
    friend class EventBus;

    // Private constructor - only friends can create handles
    SubscriptionHandle(const std::shared_ptr<IManager>& manager, size_t id, size_t event_index)
        : _manager(manager), _id(id), _event_index(event_index)
    {
    }

  public:
    /// Default constructor creates invalid handle
    SubscriptionHandle() noexcept = default;

    /// Move constructor
    SubscriptionHandle(SubscriptionHandle&& other) noexcept
        : _manager(std::move(other._manager)), _id(other._id), _event_index(other._event_index)
    {
        other._id = 0;
    }

    /// Move assignment
    SubscriptionHandle& operator=(SubscriptionHandle&& other) noexcept
    {
        if (this != &other) {
            cancel();  // Cancel existing subscription
            _manager = std::move(other._manager);
            _id = other._id;
            _event_index = other._event_index;
            other._id = 0;
        }
        return *this;
    }

    /// Deleted copy operations (unique ownership)
    SubscriptionHandle(const SubscriptionHandle&) = delete;
    SubscriptionHandle& operator=(const SubscriptionHandle&) = delete;

    /// Destructor - automatically cancels subscription if active
    ~SubscriptionHandle() { cancel(); }

    /**
     * @brief Check if subscription is still active.
     * @return true if subscription is valid and not cancelled
     */
    TRLC_NODISCARD bool isActive() const noexcept { return !_manager.expired() && _id != 0; }

    /**
     * @brief Cancel the subscription.
     *
     * After calling cancel(), the subscription will no longer receive events.
     * This is idempotent - calling multiple times is safe.
     *
     * Thread-safe: Can be called concurrently with publish operations.
     */
    void cancel()
    {
        if (auto mgr = _manager.lock()) {
            mgr->unsubscribe(_event_index, _id);
            _id = 0;
        }
    }
};

// ============================================================================
// EventSubscribers - Single-event subscriber management
// ============================================================================

/**
 * @brief Manages subscribers for a single event type.
 *
 * Thread-safe: All operations are thread-safe via Guarded<>.
 *
 * @tparam Event Event type to manage subscribers for
 */
template<typename Event>
class EventSubscribers
{
    template<typename... Events>
    friend class EventBus;

  public:
    using Handler = std::function<void(const Event&)>;

    /// Default constructor
    EventSubscribers() = default;

    /**
     * @brief Subscribe to events.
     * @param handler Callable with signature void(const Event&)
     * @return Subscription ID for unsubscription
     */
    template<typename F>
    size_t subscribe(F&& handler)
    {
        size_t id = _next_id.fetch_add(1, std::memory_order_relaxed);

        Subscription sub{id, Handler(std::forward<F>(handler))};

        _subscribers.with([&](auto& subs) { subs.push_back(std::move(sub)); });

        return id;
    }

    /**
     * @brief Publish event to all subscribers.
     * @param event Event to publish
     * @param policy Execution policy to use for handler invocation
     *
     * Takes snapshot of subscribers to avoid holding lock during callbacks.
     * Handlers are invoked via the provided execution policy.
     * If a handler throws, the exception is caught and not propagated.
     */
    void publish(const Event& event, const IExecutionPolicy& policy)
    {
        // Take snapshot of subscribers to avoid holding lock during callbacks
        std::vector<Handler> handlers;

        _subscribers.with([&](const auto& subs) {
            handlers.reserve(subs.size());
            for (const auto& sub : subs) {
                handlers.push_back(sub.handler);
            }
        });

        // Execute handlers using policy (inline or async)
        for (const auto& handler : handlers) {
            // Wrap handler call in lambda for type erasure
            // Capture event by value for thread pool safety
            policy.execute([handler, event]() { handler(event); });
        }
    }

    /**
     * @brief Unsubscribe by ID.
     * @param id Subscription ID to remove
     */
    void unsubscribe(size_t id)
    {
        _subscribers.with([id](auto& subs) {
            auto it = std::find_if(subs.begin(), subs.end(),
                                   [id](const auto& sub) { return sub.id == id; });
            if (it != subs.end()) {
                subs.erase(it);
            }
        });
    }

    /**
     * @brief Get number of active subscribers.
     * @return Current subscriber count
     */
    TRLC_NODISCARD size_t subscriberCount() const
    {
        return _subscribers.with([](const auto& subs) { return subs.size(); });
    }

  private:
    struct Subscription {
        size_t id;
        Handler handler;
    };

    sync::Guarded<std::vector<Subscription>> _subscribers;
    std::atomic<size_t> _next_id{1};  // Start at 1 (0 = invalid)
};

// ============================================================================
// EventBus - Multi-event publish-subscribe system
// ============================================================================

/**
 * @brief Type-safe publish-subscribe event bus supporting multiple event types.
 *
 * Allows subscribing to and publishing typed events with compile-time type safety.
 * Each event type has its own subscriber list, managed independently.
 *
 * Thread-safe: All operations are thread-safe.
 *
 * Example (Inline Execution):
 * @code
 * struct UserLoggedIn { int user_id; };
 * struct DataUpdated { std::string key; int value; };
 *
 * auto bus = makeInlineEventBus<UserLoggedIn, DataUpdated>();
 *
 * auto handle = bus->subscribe<UserLoggedIn>([](const auto& e) {
 *     std::cout << "User " << e.user_id << " logged in\n";
 * });
 *
 * bus->publish(UserLoggedIn{42});
 * handle.cancel(); // Unsubscribe
 * @endcode
 *
 * Example (Thread Pool Execution):
 * @code
 * auto pool = std::make_shared<exec::ThreadPool>(4);
 * auto bus = makeThreadPoolEventBus<ImageProcessRequest>(pool);
 *
 * bus->subscribe<ImageProcessRequest>([](const auto& e) {
 *     processImage(e.path);  // Runs on thread pool
 * });
 *
 * bus->publish(ImageProcessRequest{"image.jpg"}); // Non-blocking
 * @endcode
 *
 * @tparam Events Variadic list of event types supported by this bus
 */
template<typename... Events>
class EventBus : public std::enable_shared_from_this<EventBus<Events...>>,
                 public SubscriptionHandle::IManager
{
  public:
    /**
     * @brief Construct with execution policy.
     * @param policy Execution policy (defaults to inline)
     *
     * Use for custom policy or explicit policy selection.
     */
    explicit EventBus(
        std::shared_ptr<IExecutionPolicy> policy = std::make_shared<InlineExecutionPolicy>())
        : _execution_policy(std::move(policy))
    {
    }

    /**
     * @brief Subscribe to events of type Event.
     * @tparam Event Event type to subscribe to (must be in Events...)
     * @param handler Callable with signature void(const Event&)
     * @return SubscriptionHandle for managing subscription lifecycle
     *
     * Example:
     * @code
     * auto handle = bus->subscribe<MyEvent>([](const MyEvent& e) {
     *     // Handle event
     * });
     * @endcode
     */
    template<typename Event, typename F>
    SubscriptionHandle subscribe(F&& handler)
    {
        static_assert((std::is_same_v<Event, Events> || ...),
                      "Event type not supported by this EventBus");

        constexpr size_t event_index = eventIndex<Event>();
        auto& subscribers = std::get<event_index>(_subscribers);

        size_t id = subscribers.subscribe(std::forward<F>(handler));

        // Create handle with shared_ptr to this EventBus as manager
        auto mgr = std::static_pointer_cast<SubscriptionHandle::IManager>(this->shared_from_this());
        return SubscriptionHandle(mgr, id, event_index);
    }

    /**
     * @brief Publish event to all subscribers.
     * @tparam Event Event type to publish (must be in Events...)
     * @param event Event to publish
     *
     * All subscribers for this event type will be notified using the execution policy.
     * - InlineExecutionPolicy: Handlers execute sequentially on calling thread
     * - ThreadPoolExecutionPolicy: Handlers execute concurrently on thread pool
     *
     * Example:
     * @code
     * bus->publish(UserLoggedIn{42});
     * @endcode
     */
    template<typename Event>
    void publish(const Event& event)
    {
        static_assert((std::is_same_v<Event, Events> || ...),
                      "Event type not supported by this EventBus");

        constexpr size_t event_index = eventIndex<Event>();
        auto& subscribers = std::get<event_index>(_subscribers);

        // Pass execution policy to publish
        subscribers.publish(event, *_execution_policy);
    }

    /**
     * @brief Get number of subscribers for a specific event type.
     * @tparam Event Event type to query
     * @return Number of active subscribers for this event type
     */
    template<typename Event>
    TRLC_NODISCARD size_t subscriberCount() const
    {
        static_assert((std::is_same_v<Event, Events> || ...),
                      "Event type not supported by this EventBus");

        constexpr size_t event_index = eventIndex<Event>();
        return std::get<event_index>(_subscribers).subscriberCount();
    }

  private:
    // Tuple of EventSubscribers for each event type (no policy template param)
    std::tuple<EventSubscribers<Events>...> _subscribers;

    // Execution policy stored separately
    std::shared_ptr<IExecutionPolicy> _execution_policy;

    // IManager interface implementation
    void unsubscribe(size_t event_index, size_t id) override
    {
        unsubscribeHelper(event_index, id, std::index_sequence_for<Events...>{});
    }

    // Helper to find event type index at compile time
    template<typename Event>
    static constexpr size_t eventIndex()
    {
        return indexOfType<Event, Events...>();
    }

    // Recursive template to find index of type in parameter pack
    template<typename T, typename First, typename... Rest>
    static constexpr size_t indexOfType()
    {
        if constexpr (std::is_same_v<T, First>) {
            return 0;
        } else {
            return 1 + indexOfType<T, Rest...>();
        }
    }

    // Helper for runtime dispatch in unsubscribe
    template<size_t... Is>
    void unsubscribeHelper(size_t event_index, size_t id, std::index_sequence<Is...> /*seq*/)
    {
        // Use fold expression to dispatch to correct subscriber list
        (void)((event_index == Is ? (std::get<Is>(_subscribers).unsubscribe(id), true) : false) ||
               ...);
    }
};

// ============================================================================
// Factory Functions
// ============================================================================

/**
 * @brief Create EventBus with inline (synchronous) execution policy.
 * @tparam Events Event types supported by the bus
 * @return shared_ptr to EventBus with InlineExecutionPolicy
 *
 * Handlers execute immediately on the publishing thread.
 * Best for low-latency, lightweight handlers (<10μs).
 *
 * Example:
 * @code
 * auto bus = makeInlineEventBus<UserLoggedIn, DataUpdated>();
 * auto handle = bus->subscribe<UserLoggedIn>([](const auto& e) {
 *     updateUI(e.user_id);  // Fast operation
 * });
 * bus->publish(UserLoggedIn{42});  // Executes immediately
 * @endcode
 */
template<typename... Events>
std::shared_ptr<EventBus<Events...>> makeInlineEventBus()
{
    return std::make_shared<EventBus<Events...>>(std::make_shared<InlineExecutionPolicy>());
}

/**
 * @brief Create EventBus with thread pool execution policy.
 * @tparam Events Event types supported by the bus
 * @param pool Shared thread pool for async handler execution
 * @return shared_ptr to EventBus with ThreadPoolExecutionPolicy
 *
 * Handlers execute asynchronously on the thread pool.
 * Best for CPU-intensive handlers (>100μs), high concurrency, I/O-bound operations.
 *
 * @note Events must be copyable or movable.
 * @note Handlers may execute in parallel and out of order.
 *
 * Example:
 * @code
 * auto pool = std::make_shared<exec::ThreadPool>(8);
 * auto bus = makeThreadPoolEventBus<ImageProcessRequest>(pool);
 *
 * bus->subscribe<ImageProcessRequest>([](const auto& e) {
 *     processImage(e.path);  // Runs on thread pool (50ms operation)
 * });
 *
 * bus->publish(ImageProcessRequest{"image.jpg"});  // Non-blocking, returns immediately
 * @endcode
 */
template<typename... Events>
std::shared_ptr<EventBus<Events...>> makeThreadPoolEventBus(std::shared_ptr<exec::ThreadPool> pool)
{
    return std::make_shared<EventBus<Events...>>(
        std::make_shared<ThreadPoolExecutionPolicy>(std::move(pool)));
}

/**
 * @brief Create EventBus with default inline execution (legacy compatibility).
 * @tparam Events Event types supported by the bus
 * @return shared_ptr to EventBus with InlineExecutionPolicy
 *
 * @deprecated Use makeInlineEventBus() for clarity.
 */
template<typename... Events>
std::shared_ptr<EventBus<Events...>> makeEventBus()
{
    return makeInlineEventBus<Events...>();
}

}  // namespace trlc::threadsafe::patterns
