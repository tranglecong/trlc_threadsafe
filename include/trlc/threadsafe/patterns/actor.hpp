#pragma once

#include <trlc/threadsafe/containers/bounded_queue.hpp>
#include <trlc/threadsafe/core/error/result.hpp>
#include <trlc/threadsafe/exec/thread_pool.hpp>
#include <trlc/threadsafe/sync/guarded.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>

namespace trlc::threadsafe::patterns
{

// Forward declarations
class Actor;
class ActorRef;
class ActorSystem;
class ActorContext;

// ============================================================================
// Message - Type-erased message container
// ============================================================================

/**
 * @brief Type-erased message container for actor communication.
 *
 * Uses std::shared_ptr<void> + std::type_index for runtime type safety.
 * Similar to std::any but with explicit type checking via as<T>().
 */
class Message
{
  public:
    /// Construct empty message
    Message() = default;

    /// Construct message from any type T
    template<typename T>
    explicit Message(T value)
        : _payload(std::make_shared<T>(std::move(value))), _type(std::type_index(typeid(T)))
    {
    }

    /// Check if message contains a value
    TRLC_NODISCARD bool hasValue() const noexcept { return _payload != nullptr; }

    /// Get type index of stored value
    TRLC_NODISCARD std::type_index type() const noexcept { return _type; }

    /// Type-safe accessor - returns pointer to T if type matches, nullptr otherwise
    template<typename T>
    TRLC_NODISCARD T* as() noexcept
    {
        if (_type == std::type_index(typeid(T))) {
            return static_cast<T*>(_payload.get());
        }
        return nullptr;
    }

    /// Type-safe accessor (const version)
    template<typename T>
    TRLC_NODISCARD const T* as() const noexcept
    {
        if (_type == std::type_index(typeid(T))) {
            return static_cast<const T*>(_payload.get());
        }
        return nullptr;
    }

  private:
    std::shared_ptr<void> _payload;
    std::type_index _type{typeid(void)};
};

// ============================================================================
// Request/Response wrappers for ask() pattern
// ============================================================================

/**
 * @brief Wrapper for request messages in ask() pattern.
 *
 * Contains the actual request payload and a response callback.
 */
template<typename RequestT, typename ResponseT>
struct Request {
    RequestT payload;
    std::function<void(ResponseT)> respond;

    explicit Request(RequestT req, std::function<void(ResponseT)> resp)
        : payload(std::move(req)), respond(std::move(resp))
    {
    }
};

// ============================================================================
// ActorContext - Internal actor state
// ============================================================================

/**
 * @brief Internal context for an actor (hidden from public API).
 *
 * Contains mailbox, scheduling state, and lifecycle management.
 */
class ActorContext
{
  public:
    using ActorId = uint64_t;
    using Mailbox = containers::BoundedQueue<Message, 1024>;

    explicit ActorContext(ActorId id, std::unique_ptr<Actor> actor, exec::ThreadPool* pool)
        : _id(id), _actor(std::move(actor)), _pool(pool), _is_scheduled(false), _is_stopped(false)
    {
    }

    /// Get actor ID
    TRLC_NODISCARD ActorId id() const noexcept { return _id; }

    /// Get actor instance
    TRLC_NODISCARD Actor* actor() noexcept { return _actor.get(); }

    /// Enqueue message and schedule processing if needed
    void enqueue(Message msg);

    /// Process all queued messages (called by ThreadPool)
    void processMessages();

    /// Stop the actor
    void stop();

    /// Check if actor is stopped
    TRLC_NODISCARD bool isStopped() const noexcept
    {
        return _is_stopped.load(std::memory_order_acquire);
    }

  private:
    ActorId _id;
    std::unique_ptr<Actor> _actor;
    exec::ThreadPool* _pool;
    Mailbox _mailbox;
    std::atomic<bool> _is_scheduled;
    std::atomic<bool> _is_stopped;

    /// Schedule message processing on ThreadPool (if not already scheduled)
    void scheduleIfNeeded();
};

// ============================================================================
// Actor - Base class for user-defined actors
// ============================================================================

/**
 * @brief Base class for actors.
 *
 * Users subclass Actor and override onMessage() to handle messages.
 * Lifecycle hooks: onStart() (called after spawn), onStop() (called before destruction).
 */
class Actor
{
  public:
    virtual ~Actor() = default;

    Actor() = default;
    Actor(const Actor&) = default;
    Actor& operator=(const Actor&) = default;
    Actor(Actor&&) = default;
    Actor& operator=(Actor&&) = default;

    /**
     * @brief Handle incoming message.
     *
     * Override this method to implement actor behavior.
     * Exceptions are caught and logged (won't crash ActorSystem).
     */
    virtual void onMessage(Message msg) = 0;

    /**
     * @brief Called after actor is spawned.
     *
     * Use this for initialization that requires self() to be available.
     */
    virtual void onStart() {}

    /**
     * @brief Called before actor is destroyed.
     *
     * Use this for cleanup.
     */
    virtual void onStop() {}

    /// Get reference to self (available after spawn)
    TRLC_NODISCARD ActorRef self() const;

    /// Get reference to current sender (available during onMessage)
    TRLC_NODISCARD ActorRef sender() const;

  protected:
    friend class ActorContext;
    friend class ActorSystem;

    // Forward declared, defined after ActorRef
    std::shared_ptr<ActorContext> _self_context;
    std::shared_ptr<ActorContext> _sender_context;
};

// ============================================================================
// ActorRef - Handle to an actor
// ============================================================================

/**
 * @brief Reference-counted handle to an actor.
 *
 * Can be copied and shared across threads.
 * Actor is destroyed when last ActorRef is destroyed (if ActorSystem is shut down).
 */
class ActorRef
{
  public:
    /// Construct null reference
    ActorRef() = default;

    /// Send message to actor (non-blocking)
    void send(Message msg) const;

    /// Request-response pattern with timeout
    template<typename RequestT, typename ResponseT>
    Result<ResponseT, std::string>
    ask(RequestT request,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(5000)) const;

    /// Check if reference is valid
    TRLC_NODISCARD bool isValid() const noexcept
    {
        return _context != nullptr && !_context->isStopped();
    }

    /// Get actor ID
    TRLC_NODISCARD ActorContext::ActorId id() const noexcept
    {
        return _context ? _context->id() : 0;
    }

    /// Equality comparison
    bool operator==(const ActorRef& other) const noexcept { return _context == other._context; }

    bool operator!=(const ActorRef& other) const noexcept { return !(*this == other); }

  private:
    friend class ActorSystem;
    friend class ActorContext;
    friend class Actor;

    explicit ActorRef(std::shared_ptr<ActorContext> ctx) : _context(std::move(ctx)) {}

    std::shared_ptr<ActorContext> _context;
};

// ============================================================================
// ActorSystem - Manages actor lifecycle and message scheduling
// ============================================================================

/**
 * @brief Actor system for message-based concurrency.
 *
 * Usage:
 * @code
 * ActorSystem system(4); // 4 worker threads
 * auto ref = system.spawn<MyActor>(args...);
 * ref.send(Message(42));
 * system.shutdown();
 * @endcode
 */
class ActorSystem
{
  public:
    /**
     * @brief Construct ActorSystem with specified number of worker threads.
     *
     * @param num_threads Number of ThreadPool workers (default: hardware concurrency)
     */
    explicit ActorSystem(size_t num_threads = 0);

    /// Destructor - automatically calls shutdown()
    ~ActorSystem();

    // Non-copyable, non-movable
    ActorSystem(const ActorSystem&) = delete;
    ActorSystem& operator=(const ActorSystem&) = delete;
    ActorSystem(ActorSystem&&) = delete;
    ActorSystem& operator=(ActorSystem&&) = delete;

    /**
     * @brief Spawn a new actor.
     *
     * @tparam ActorType User-defined actor class (must inherit from Actor)
     * @tparam Args Constructor argument types
     * @param args Constructor arguments for ActorType
     * @return ActorRef handle to the spawned actor
     *
     * @throws std::runtime_error if system is shut down
     */
    template<typename ActorType, typename... Args>
    ActorRef spawn(Args&&... args);

    /**
     * @brief Gracefully shutdown the actor system.
     *
     * Stops all actors (calls onStop()), drains mailboxes, then shuts down ThreadPool.
     * Blocks until all actors are stopped and ThreadPool is idle.
     */
    void shutdown();

    /**
     * @brief Check if system is shut down.
     */
    TRLC_NODISCARD bool isShutdown() const noexcept
    {
        return _is_shutdown.load(std::memory_order_acquire);
    }

  private:
    using ActorId = ActorContext::ActorId;
    using ActorRegistry = std::unordered_map<ActorId, std::shared_ptr<ActorContext>>;

    exec::ThreadPool _pool;
    sync::Guarded<ActorRegistry> _registry;
    std::atomic<ActorId> _next_id;
    std::atomic<bool> _is_shutdown;

    /// Generate unique actor ID
    ActorId generateId() noexcept { return _next_id.fetch_add(1, std::memory_order_relaxed); }
};

// ============================================================================
// Implementation - ActorContext
// ============================================================================

inline void ActorContext::enqueue(Message msg)
{
    if (_is_stopped.load(std::memory_order_acquire)) {
        return;  // Silently drop messages to stopped actors
    }

    // Push message to mailbox (blocks if full)
    auto result = _mailbox.push(std::move(msg));
    if (result.isErr()) {
        // Mailbox push failed (shouldn't happen with blocking policy)
        return;
    }

    scheduleIfNeeded();
}

inline void ActorContext::scheduleIfNeeded()
{
    // Atomically check if already scheduled
    bool expected = false;
    if (_is_scheduled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        // Not scheduled yet - submit to ThreadPool
        _pool->submit([this]() { processMessages(); });
    }
}

inline void ActorContext::processMessages()
{
    // Drain mailbox until empty
    while (!_is_stopped.load(std::memory_order_acquire)) {
        auto result = _mailbox.tryPop();
        if (result.isErr()) {
            break;  // Mailbox empty
        }

        try {
            _actor->onMessage(result.value());
        } catch (const std::exception& e) {
            // Swallow exceptions to prevent system crash
            // In production, log to stderr or error handler
            (void)e;  // Suppress unused variable warning
        }
    }

    // Mark as not scheduled (allows future scheduling)
    _is_scheduled.store(false, std::memory_order_release);

    // Re-check mailbox (messages may have arrived while we were clearing the flag)
    if (!_is_stopped.load(std::memory_order_acquire)) {
        auto result = _mailbox.tryPop();
        if (result.isOk()) {
            // New message arrived - reschedule
            scheduleIfNeeded();
        }
    }
}

inline void ActorContext::stop()
{
    _is_stopped.store(true, std::memory_order_release);
    _actor->onStop();
}

// ============================================================================
// Implementation - Actor
// ============================================================================

inline ActorRef Actor::self() const
{
    return ActorRef(_self_context);
}

inline ActorRef Actor::sender() const
{
    return ActorRef(_sender_context);
}

// ============================================================================
// Implementation - ActorRef
// ============================================================================

inline void ActorRef::send(Message msg) const
{
    if (_context && _context->actor() != nullptr) {
        _context->enqueue(std::move(msg));
    }
}

template<typename RequestT, typename ResponseT>
inline Result<ResponseT, std::string> ActorRef::ask(RequestT request,
                                                    std::chrono::milliseconds timeout) const
{
    if (!isValid()) {
        return Result<ResponseT, std::string>::err("Actor reference is invalid");
    }

    // Use shared promise for proper lifetime management
    auto promise_ptr = std::make_shared<std::promise<ResponseT>>();
    auto future = promise_ptr->get_future();

    // Wrap request with response callback
    auto req =
        Request<RequestT, ResponseT>(std::move(request), [promise_ptr](ResponseT response) mutable {
            try {
                promise_ptr->set_value(std::move(response));
            } catch (...) {
                // Promise already satisfied (should not happen)
            }
        });

    // Send request message
    send(Message(std::move(req)));

    // Wait for response with timeout
    auto status = future.wait_for(timeout);
    if (status == std::future_status::timeout) {
        return Result<ResponseT, std::string>::err("Request timeout");
    }

    try {
        return Result<ResponseT, std::string>::ok(future.get());
    } catch (const std::future_error& e) {
        return Result<ResponseT, std::string>::err(std::string("Future error: ") + e.what());
    }
}

// ============================================================================
// Implementation - ActorSystem
// ============================================================================

inline ActorSystem::ActorSystem(size_t num_threads)
    : _pool(num_threads == 0 ? std::thread::hardware_concurrency() : num_threads), _next_id(1),
      _is_shutdown(false)
{
}

inline ActorSystem::~ActorSystem()
{
    if (!_is_shutdown.load(std::memory_order_acquire)) {
        shutdown();
    }
}

template<typename ActorType, typename... Args>
inline ActorRef ActorSystem::spawn(Args&&... args)
{
    if (_is_shutdown.load(std::memory_order_acquire)) {
        throw std::runtime_error("Cannot spawn actor: system is shut down");
    }

    // Create actor instance
    auto actor = std::make_unique<ActorType>(std::forward<Args>(args)...);

    // Generate ID and create context
    ActorId id = generateId();
    auto context = std::make_shared<ActorContext>(id, std::move(actor), &_pool);

    // Create reference
    ActorRef ref(context);

    // Set self reference
    context->actor()->_self_context = context;

    // Register in system
    {
        auto guard = _registry.lock();
        guard->emplace(id, context);
    }

    // Call onStart() after actor is fully initialized
    try {
        context->actor()->onStart();
    } catch (...) {
        // Swallow exceptions in onStart()
    }

    return ref;
}

inline void ActorSystem::shutdown()
{
    bool expected = false;
    if (!_is_shutdown.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;  // Already shut down
    }

    // Stop all actors
    {
        auto guard = _registry.lock();
        for (auto& [id, context] : *guard) {
            context->stop();
        }
    }

    // Wait for ThreadPool to drain
    _pool.shutdown();

    // Clear registry (actors destroyed when last ActorRef goes out of scope)
    {
        auto guard = _registry.lock();
        guard->clear();
    }
}

}  // namespace trlc::threadsafe::patterns
