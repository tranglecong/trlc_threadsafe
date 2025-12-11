cmake_minimum_required(VERSION 3.15)

# Showcase examples - demonstrate library's most interesting features
add_executable(result_railway result_railway.cpp)
target_link_libraries(result_railway PRIVATE trlc::threadsafe)

add_executable(eventbus_policies eventbus_policies.cpp)
target_link_libraries(eventbus_policies PRIVATE trlc::threadsafe)

add_executable(channel_select channel_select.cpp)
target_link_libraries(channel_select PRIVATE trlc::threadsafe)

add_executable(queue_overflow queue_overflow.cpp)
target_link_libraries(queue_overflow PRIVATE trlc::threadsafe)

add_executable(pipeline_backpressure pipeline_backpressure.cpp)
target_link_libraries(pipeline_backpressure PRIVATE trlc::threadsafe)

add_executable(threadpool_work_stealing threadpool_work_stealing.cpp)
target_link_libraries(threadpool_work_stealing PRIVATE trlc::threadsafe)
