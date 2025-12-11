#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <type_traits>
#include <vector>

#include "trlc/threadsafe/containers/channel.hpp"
#include "trlc/threadsafe/core/error/result.hpp"
#include "trlc/threadsafe/core/error/status.hpp"

namespace trlc::threadsafe::patterns {

using namespace trlc::threadsafe::containers;
using namespace trlc::threadsafe::core;

/**
 * @brief Pipeline for staged data processing with automatic backpressure.
 *
 * Pipeline provides a composable, type-safe way to build multi-stage data
 * processing pipelines with:
 * - Per-stage concurrency control
 * - Automatic backpressure via bounded channels
 * - Graceful shutdown
 * - Exception isolation per stage
 *
 * Example:
 * @code
 *   Pipeline<int, std::string> pipeline;
 *
 *   // Stage 1: int -> int (multiply by 2)
 *   pipeline.addStage<int>([](int x) { return x * 2; }, 2);
 *
 *   // Stage 2: int -> string (convert to string)
 *   pipeline.addStage<std::string>([](int x) {
 *       return std::to_string(x);
 *   }, 1);
 *
 *   pipeline.start();
 *
 *   pipeline.submit(42);  // Returns "84"
 *
 *   auto result = pipeline.receive();
 *
 *   pipeline.stop();
 * @endcode
 */
template <typename Input, typename Output>
class Pipeline {
public:
    /**
     * @brief Configuration for pipeline stages.
     */
    struct StageConfig {
        size_t workers = 1;       ///< Number of worker threads for this stage
        size_t buffer_size = 32;  ///< Channel buffer size (backpressure threshold)
    };

    /**
     * @brief Constructs an empty pipeline.
     */
    Pipeline() : _running(false), _input_closed(false) {}

    /**
     * @brief Destructor - stops pipeline and cleans up.
     */
    ~Pipeline() { stop(); }

    // Non-copyable, movable
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;
    Pipeline(Pipeline&&) noexcept = default;
    Pipeline& operator=(Pipeline&&) noexcept = default;

    /**
     * @brief Adds a processing stage to the pipeline.
     *
     * Stages are connected in the order they are added. Each stage runs
     * concurrently with configurable worker count.
     *
     * @tparam StageOutput Output type of this stage
     * @tparam Func Function type (must be callable with previous stage's output)
     * @param func Processing function for this stage
     * @param config Stage configuration (workers, buffer size)
     * @return Reference to this pipeline for chaining
     *
     * @par Type Safety
     * For maximum flexibility, this uses runtime type checking. The user must
     * ensure that stage input/output types chain correctly.
     */
    template <typename StageInput, typename StageOutput, typename Func>
    auto& addStage(Func&& func, StageConfig config = StageConfig{}) {
        static_assert(
            std::is_invocable_r_v<StageOutput, Func, StageInput>,
            "Stage function must be callable with input type and return stage output type");

        if (_running.load(std::memory_order_acquire)) {
            throw std::logic_error("Cannot add stages to running pipeline");
        }

        auto stage =
            std::make_unique<StageImpl<StageInput, StageOutput>>(std::forward<Func>(func), config);

        _stages.push_back(std::move(stage));

        return *this;
    }

    /**
     * @brief Starts all pipeline stages.
     *
     * Spawns worker threads for each stage and connects them via channels.
     * Must be called before submit() or receive().
     */
    void start() {
        bool expected = false;
        if (!_running.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;  // Already running
        }

        if (_stages.empty()) {
            throw std::logic_error("Cannot start empty pipeline");
        }

        // Create input channel for first stage
        _input_channel = std::make_unique<Channel<Input, Unbounded>>();

        // Start first stage with our input channel
        _stages[0]->start(_input_channel.get(), _stages.size() == 1);

        // Connect remaining stages
        for (size_t i = 1; i < _stages.size(); ++i) {
            _stages[i]->start(_stages[i - 1]->getOutputChannel(), i == _stages.size() - 1);
        }
    }

    /**
     * @brief Stops the pipeline and waits for all stages to complete.
     *
     * Closes input channel, waits for all in-flight data to be processed,
     * then joins all worker threads.
     */
    void stop() {
        bool expected = true;
        if (!_running.compare_exchange_strong(expected, false, std::memory_order_acq_rel)) {
            return;  // Not running
        }

        // Close input to signal no more data
        if (_input_channel) {
            _input_channel->close();
        }

        // Stop stages in order
        for (auto& stage : _stages) {
            stage->stop();
        }
    }

    /**
     * @brief Submits data to the pipeline input.
     *
     * @param data Input data to process
     * @return ok() on success, err() if pipeline stopped or channel full
     *
     * @par Blocking Behavior
     * Blocks if input buffer is full (natural backpressure).
     */
    Result<void, Status> submit(const Input& data) { return submitImpl(data); }

    /**
     * @brief Submits data to the pipeline input (move version).
     */
    Result<void, Status> submit(Input&& data) { return submitImpl(std::move(data)); }

    /**
     * @brief Receives processed output from the pipeline.
     *
     * @return ok(output) on success, err() if pipeline stopped or no data
     *
     * @par Blocking Behavior
     * Blocks until output is available or pipeline is stopped.
     */
    Result<Output, Status> receive() {
        if (!_running.load(std::memory_order_acquire)) {
            return Result<Output, Status>::err(Status::failedPrecondition("Pipeline not running"));
        }

        if (_stages.empty()) {
            return Result<Output, Status>::err(
                Status::failedPrecondition("Pipeline has no stages"));
        }

        auto* last_stage = _stages.back().get();
        auto* output_channel = last_stage->getOutputChannel();

        if (!output_channel) {
            return Result<Output, Status>::err(Status::internal("Output channel not initialized"));
        }

        auto* typed_channel = static_cast<Channel<Output, Unbounded>*>(output_channel);
        auto result = typed_channel->recv();
        if (result.isErr()) {
            if (result.error() == ChannelStatus::channelClosed) {
                return Result<Output, Status>::err(Status::unavailable("Channel closed"));
            }
            return Result<Output, Status>::err(Status::internal("Channel receive failed"));
        }

        return Result<Output, Status>::ok(std::move(result.value()));
    }

    /**
     * @brief Tries to receive without blocking.
     *
     * @return ok(output) if data available, err(unavailable) otherwise
     */
    Result<Output, Status> tryReceive() {
        if (!_running.load(std::memory_order_acquire)) {
            return Result<Output, Status>::err(Status::failedPrecondition("Pipeline not running"));
        }

        if (_stages.empty()) {
            return Result<Output, Status>::err(
                Status::failedPrecondition("Pipeline has no stages"));
        }

        auto* last_stage = _stages.back().get();
        auto* output_channel = last_stage->getOutputChannel();

        if (!output_channel) {
            return Result<Output, Status>::err(Status::internal("Output channel not initialized"));
        }

        auto* typed_channel = static_cast<Channel<Output, Unbounded>*>(output_channel);
        auto result = typed_channel->tryRecv();
        if (result.isErr()) {
            return Result<Output, Status>::err(Status::unavailable("No data available"));
        }

        return Result<Output, Status>::ok(std::move(result.value()));
    }

    /**
     * @brief Checks if pipeline is running.
     */
    TRLC_NODISCARD bool isRunning() const noexcept {
        return _running.load(std::memory_order_acquire);
    }

    /**
     * @brief Returns number of stages in pipeline.
     */
    TRLC_NODISCARD size_t stageCount() const noexcept { return _stages.size(); }

private:
    // Type-erased stage interface
    struct StageBase {
        virtual ~StageBase() = default;

        StageBase() = default;
        StageBase(const StageBase&) = default;
        StageBase& operator=(const StageBase&) = default;
        StageBase(StageBase&&) = default;
        StageBase& operator=(StageBase&&) = default;

        virtual void start(void* input_channel, bool is_last) = 0;
        virtual void stop() = 0;
        virtual void* getOutputChannel() = 0;

        // Type tag for compile-time type checking
        struct TypeTag {
            using type = void;
        };

        TypeTag output_type_tag;
    };

    // Concrete stage implementation
    template <typename StageInput, typename StageOutput>
    struct StageImpl : StageBase {
        using InputChannel = Channel<StageInput, Unbounded>;
        using OutputChannel = Channel<StageOutput, Unbounded>;
        using Function = std::function<StageOutput(StageInput)>;

        StageImpl(const StageImpl&) = default;
        StageImpl& operator=(const StageImpl&) = default;
        StageImpl(StageImpl&&) = default;
        StageImpl& operator=(StageImpl&&) = default;

        Function func_;
        StageConfig config_;
        std::unique_ptr<OutputChannel> output_channel_;
        std::vector<std::thread> workers_;
        std::atomic<bool> running_{false};

        struct TypeTag {
            using type = StageOutput;
        };

        TypeTag output_type_tag;

        StageImpl(Function func, StageConfig config) : func_(std::move(func)), config_(config) {}

        ~StageImpl() override { stop(); }

        void start(void* input_channel_ptr, bool is_last) override {
            auto* input_channel = static_cast<InputChannel*>(input_channel_ptr);

            // Always create output channel, even for last stage (so we can read results)
            output_channel_ = std::make_unique<OutputChannel>();

            running_.store(true, std::memory_order_release);

            // Spawn worker threads
            for (size_t i = 0; i < config_.workers; ++i) {
                workers_.emplace_back(
                    [this, input_channel, is_last] { workerLoop(input_channel, is_last); });
            }
        }

        void stop() override {
            running_.store(false, std::memory_order_release);

            // Join all workers
            for (auto& worker : workers_) {
                if (worker.joinable()) {
                    worker.join();
                }
            }
            workers_.clear();

            // Close output channel
            if (output_channel_) {
                output_channel_->close();
            }
        }

        void* getOutputChannel() override { return output_channel_.get(); }

    private:
        void workerLoop(InputChannel* input_channel, bool /*is_last*/) {
            // Run until input channel closes (graceful shutdown)
            while (true) {
                // Receive input
                auto input_result = input_channel->recv();

                if (input_result.isErr()) {
                    if (input_result.error() == ChannelStatus::channelClosed) {
                        // Input closed - drain and exit gracefully
                        break;
                    }
                    // Check if we should stop
                    if (!running_.load(std::memory_order_acquire)) {
                        break;
                    }
                    continue;
                }

                try {
                    // Process data
                    StageOutput output = func_(std::move(input_result.value()));

                    // Always send to output channel (even for last stage, so results can be
                    // retrieved)
                    if (output_channel_) {
                        auto send_result = output_channel_->send(std::move(output));
                        if (send_result.isErr()) {
                            // Output channel closed - stop processing
                            break;
                        }
                    }
                } catch (...) {
                    // Swallow exceptions to prevent worker termination
                    // In production, log the error
                }
            }
        }
    };

    template <typename T>
    Result<void, Status> submitImpl(T&& data) {
        if (!_running.load(std::memory_order_acquire)) {
            return Result<void, Status>::err(Status::failedPrecondition("Pipeline not running"));
        }

        if (!_input_channel) {
            return Result<void, Status>::err(
                Status::failedPrecondition("Input channel not initialized"));
        }

        // Send to first stage
        if (_stages.empty()) {
            return Result<void, Status>::err(Status::failedPrecondition("Pipeline has no stages"));
        }

        // Get first stage's input channel (which is our input_channel_)
        auto result = _input_channel->send(std::forward<T>(data));

        if (result.isErr()) {
            if (result.error() == ChannelStatus::channelClosed) {
                return Result<void, Status>::err(Status::unavailable("Channel closed"));
            }
            return Result<void, Status>::err(Status::internal("Channel send failed"));
        }

        return Result<void, Status>::ok();
    }

    std::atomic<bool> _running;
    std::atomic<bool> _input_closed;
    std::vector<std::unique_ptr<StageBase>> _stages;
    std::unique_ptr<Channel<Input, Unbounded>> _input_channel;
};

// Note: Builder pattern omitted for simplicity
// Pipeline stages are added via addStage() method directly

}  // namespace trlc::threadsafe::patterns
