#include "CashThreading.h"
#include "CashMath.h"
#include "CashSystem.h"

#include "Tracy.hpp"

#include <chrono>

#define ASYNC

Threading::Threading()
    : m_semaphore(0)
{
#ifdef ASYNC
    i32 usableCores = Max<i32>(1, g_sysinfo.threads - 1);
#else
    u32 usableCores = 1;
#endif
    for (i32 i = 0; i < usableCores; ++i)
    {
        ThreadData data;
        Sprintf(data.name, "Thread: %i", i);
        data.index = i;
        m_threads.push_back(std::thread(&Threading::ThreadFunction, data));
    }
    m_running = true;
}
Threading::~Threading()
{
    m_running = false;
    m_semaphore.release(m_threads.size());

    for (std::thread& thread : m_threads)
        if (thread.joinable())
            thread.join();
}

[[nodiscard]] Job* Threading::AcquireJob()
{
    ZoneScopedN("Acquire Job");
    TRACY_LOCK(m_jobVectorMutex);
    if (m_jobs.empty())
        return nullptr;
    m_jobsInFlight++;

    Job* job = m_jobs[0];
    m_jobs.erase(m_jobs.begin());
    TracyPlot("Jobs waiting", (i64)m_jobs.size());
    return job;
}

void Threading::SubmitJob(Job* job)
{
    ZoneScopedN("Submit Job");
    TRACY_LOCK(m_jobVectorMutex);
    m_jobs.push_back(job);
    TracyPlot("Jobs waiting", (i64)m_jobs.size());
    m_semaphore.release();
}

i32 Threading::ThreadFunction(ThreadData data)
{
    Threading& MT = GetInstance();
    tracy::SetThreadName(data.name.data);

    while (true)
    {
        MT.m_semaphore.acquire();
        if (!MT.m_running)
            break;

        Job* job = MT.AcquireJob();
        ASSERT(job);
        if (job == nullptr)
            continue;

        if (job->status)
        {
            ASSERT(*job->status == AsyncStatus_Empty);
            *job->status = AsyncStatus_Fetching;
        }
        {
            ZoneScopedN("Run Job");
            job->RunJob();
        }
        if (job->status)
        {
            ASSERT(*job->status == AsyncStatus_Fetching);
            *job->status = AsyncStatus_FetchedSuccess;
        }

        MT.m_jobsInFlight--;
        delete job;
        ArenaClear(&g_arena);
    }
    return 0;
}

void Threading::ForceQuit()
{
    for (auto& t : m_threads)
    {
        t.detach();
        t.~thread();
    }
}

std::thread::id mainThreadID = std::this_thread::get_id();
bool OnMainThread()
{
    return mainThreadID == std::this_thread::get_id();
}

const char* GetAsyncStatusString(AsyncStatus status)
{
    switch (status)
    {
    case AsyncStatus_Empty:             return "Empty";
    case AsyncStatus_Fetching:          return "Fetching";
    case AsyncStatus_FetchedSuccess:    return "FetchedSuccess";
    case AsyncStatus_FetchedFailed:     return "FetchedFailed";
    case AsyncStatus_Completed:         return "Completed";
    default: FAIL; return "";
    }
}