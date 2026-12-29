#pragma once
/**
	@file
	@brief thread pool for a parallel-for
	@author MITSUNARI Shigeo(@herumi)
	@license modified new BSD license
	http://opensource.org/licenses/BSD-3-Clause

	mcl::threadpool::parallelFor(task, arg, n, nt) runs the n tasks by at most nt threads (the caller is one of them).
	This header defines the static variables of the pool in an anonymous namespace,
	so include it from only one translation unit of a module (src/fp.cpp).
	It does not depend on the other parts of mcl.
	MCL_THREAD_POOL (defined in mcl/config.hpp; 1 if it is not defined)
	0: no pool (the threads are created and joined by each call)
	1: the pool has its own workers (pthread or the Windows threads).
		on Windows the module (exe or DLL) which contains the pool is pinned at the first parallel call, so a DLL is not unloaded by FreeLibrary after that.
	2: the thread pool of the OS (Windows only; the same as 1 on the other OSes)
*/
#include <stdlib.h>
#include <cybozu/atomic.hpp>
#include <cybozu/thread.hpp>

#ifndef MCL_THREAD_POOL
	#define MCL_THREAD_POOL 1
#endif

namespace mcl { namespace threadpool {

// the same as mcl::ec::ParallelForTask
typedef void (*Task)(size_t begin, size_t end, size_t tid, void *arg);

namespace {

/*
	the n tasks are taken one by one from the shared counter *next by the threads (cybozu::AtomicAdd),
	so a slow thread (an efficiency core of a hybrid CPU) takes fewer tasks and the others do not wait for it
*/
struct ParallelForThreadArg {
	Task task;
	void *arg;
	size_t *next; // the shared counter of the next task
	size_t n;
	size_t tid;
	cybozu::thread::ThreadHandle hdl;
	bool created; // the thread of hdl is created
};

#ifdef _WIN32
unsigned __stdcall parallelForThreadEntry(void *p)
#else
void* parallelForThreadEntry(void *p)
#endif
{
	const ParallelForThreadArg& a = *(const ParallelForThreadArg*)p;
	for (;;) {
		const size_t i = cybozu::AtomicAdd(a.next, size_t(1));
		if (i >= a.n) break;
		a.task(i, i + 1, a.tid, a.arg);
	}
	return 0;
}

// nt - 1 threads are created and joined (2 <= nt <= n)
static void parallelForThreadSpawn(Task task, void *arg, size_t n, size_t nt)
{
	ParallelForThreadArg *args = (ParallelForThreadArg*)malloc(sizeof(ParallelForThreadArg) * nt);
	if (args == 0) {
		task(0, n, 0, arg);
		return;
	}
	size_t next = 0;
	for (size_t t = 0; t < nt; t++) {
		ParallelForThreadArg& a = args[t];
		a.task = task;
		a.arg = arg;
		a.next = &next;
		a.n = n;
		a.tid = t;
		// the caller also takes the tasks (as the thread nt - 1 or in place of a thread which could not be created)
		a.created = t + 1 < nt && cybozu::thread::Begin(a.hdl, parallelForThreadEntry, &a, 0);
		if (!a.created) parallelForThreadEntry(&a);
	}
	for (size_t t = 0; t + 1 < nt; t++) {
		if (args[t].created) cybozu::thread::Join(args[t].hdl, cybozu::thread::Infinite);
	}
	free(args);
}

// the result of pool::run
enum RunResult {
	RunDone, // all the tasks are done
	RunBusy, // another job is running (nothing is done)
	RunNoWorker // no worker is available (nothing is done)
};

#if MCL_THREAD_POOL != 0 && !defined(_WIN32)
/*
	the thread pool of parallelFor (pthread):
	the workers are created at the first parallel call (and added if a later call requires more), wait for the jobs and are joined at exit.
	one job runs at a time: a call during another job (from another thread or from a task of the job) runs all its tasks on the caller,
	because the cores are already used by the running job (creating more threads only makes them compete).
	the workers do not exist in the child of fork, so the pool is cleared in the child (pthread_atfork) and created again by the next call.
	each worker has its own condition variable and a job of k workers wakes the workers 0, ..., k - 1 (the worker i is the thread i of the job).
	if the workers share one condition variable, then small jobs wake all the workers in turn, which is slow for many threads.
*/
namespace pool {

const size_t maxWorkerN = 1024;
pthread_mutex_t s_jobMutex = PTHREAD_MUTEX_INITIALIZER; // held by the caller of the running job
pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER; // for the variables below
pthread_cond_t s_cvDone = PTHREAD_COND_INITIALIZER; // the caller waits for active == 0
pthread_cond_t s_cvWork[maxWorkerN]; // the worker i waits on cvWork[i] for a new job with i < jobWorkerN or quit (initialized when the worker is created)
pthread_t s_worker[maxWorkerN];
size_t s_workerN = 0;
size_t s_jobId = 0; // changed by each job (never 0 while a job is running)
size_t s_jobWorkerN = 0; // the workers 0, ..., jobWorkerN - 1 may join the job (0 if no job is running or all the tasks are taken)
size_t s_active = 0; // the number of the workers running the job
bool s_quit = false;
bool s_registered = false; // pthread_atfork and atexit
// the job
Task s_task = 0;
void *s_arg = 0;
size_t s_n = 0;
size_t s_next = 0; // the shared counter of the next task

void takeTasks(Task task, void *arg, size_t n, size_t tid)
{
	for (;;) {
		const size_t i = cybozu::AtomicAdd(&s_next, size_t(1));
		if (i >= n) break;
		task(i, i + 1, tid, arg);
	}
}

void* workerEntry(void *p)
{
	const size_t tid = size_t(p); // the index of the worker
	size_t jobId = 0; // the last job which the worker joined
	pthread_mutex_lock(&s_mutex);
	for (;;) {
		// a worker joins a job at most once
		while (!s_quit && (s_jobId == jobId || tid >= s_jobWorkerN)) pthread_cond_wait(&s_cvWork[tid], &s_mutex);
		if (s_quit) break;
		jobId = s_jobId;
		s_active++;
		const Task task = s_task;
		void *const arg = s_arg;
		const size_t n = s_n;
		pthread_mutex_unlock(&s_mutex);
		takeTasks(task, arg, n, tid);
		pthread_mutex_lock(&s_mutex);
		if (--s_active == 0) pthread_cond_signal(&s_cvDone);
	}
	pthread_mutex_unlock(&s_mutex);
	return 0;
}

void atforkPrepare()
{
	// wait for the running job
	pthread_mutex_lock(&s_jobMutex);
	pthread_mutex_lock(&s_mutex);
}
void atforkParent()
{
	pthread_mutex_unlock(&s_mutex);
	pthread_mutex_unlock(&s_jobMutex);
}
void atforkChild()
{
	// no worker in the child
	pthread_mutex_init(&s_jobMutex, 0);
	pthread_mutex_init(&s_mutex, 0);
	pthread_cond_init(&s_cvDone, 0);
	s_workerN = 0;
	s_jobWorkerN = 0;
	s_active = 0;
}
// join the workers
void stop()
{
	pthread_mutex_lock(&s_jobMutex);
	pthread_mutex_lock(&s_mutex);
	s_quit = true;
	const size_t workerN = s_workerN;
	s_workerN = 0;
	for (size_t i = 0; i < workerN; i++) pthread_cond_signal(&s_cvWork[i]);
	pthread_mutex_unlock(&s_mutex);
	for (size_t i = 0; i < workerN; i++) {
		pthread_join(s_worker[i], 0);
		pthread_cond_destroy(&s_cvWork[i]);
	}
	pthread_mutex_lock(&s_mutex);
	s_quit = false;
	pthread_mutex_unlock(&s_mutex);
	pthread_mutex_unlock(&s_jobMutex);
}

// 2 <= nt <= n
RunResult run(Task task, void *arg, size_t n, size_t nt)
{
	if (pthread_mutex_trylock(&s_jobMutex) != 0) return RunBusy;
	pthread_mutex_lock(&s_mutex);
	if (!s_registered) {
		s_registered = true;
		pthread_atfork(atforkPrepare, atforkParent, atforkChild);
		atexit(stop);
	}
	size_t k = nt - 1; // the number of the workers of this job
	if (k > maxWorkerN) k = maxWorkerN;
	while (s_workerN < k) {
		pthread_cond_init(&s_cvWork[s_workerN], 0);
		if (pthread_create(&s_worker[s_workerN], 0, workerEntry, (void*)s_workerN) != 0) {
			pthread_cond_destroy(&s_cvWork[s_workerN]);
			break;
		}
		s_workerN++;
	}
	if (k > s_workerN) k = s_workerN;
	if (k == 0) {
		pthread_mutex_unlock(&s_mutex);
		pthread_mutex_unlock(&s_jobMutex);
		return RunNoWorker;
	}
	s_task = task;
	s_arg = arg;
	s_n = n;
	s_next = 0;
	if (++s_jobId == 0) s_jobId = 1;
	s_jobWorkerN = k;
	s_active = 0;
	pthread_mutex_unlock(&s_mutex);
	for (size_t i = 0; i < k; i++) pthread_cond_signal(&s_cvWork[i]);
	// the caller is the thread k (the workers are 0, ..., k - 1)
	takeTasks(task, arg, n, k);
	pthread_mutex_lock(&s_mutex);
	// all the tasks are taken, so the workers which have not started yet are not needed
	s_jobWorkerN = 0;
	while (s_active > 0) pthread_cond_wait(&s_cvDone, &s_mutex);
	pthread_mutex_unlock(&s_mutex);
	pthread_mutex_unlock(&s_jobMutex);
	return RunDone;
}

} // pool
#endif

#if MCL_THREAD_POOL == 1 && defined(_WIN32)
/*
	the thread pool of parallelFor (Windows, MCL_THREAD_POOL == 1: own workers):
	the same as the pool of pthread (SRWLOCK and CONDITION_VARIABLE, Windows 7 or later).
	the workers are created at the first parallel call (and added if a later call requires more) and wait for the jobs.
	one job runs at a time: a call during another job (from another thread or from a task of the job) runs all its tasks on the caller.
	each worker has its own condition variable and a job of k workers wakes the workers 0, ..., k - 1, so all of them start soon.
	(the pool of the OS starts the callbacks one after another, which is slow for a job of many threads; see the pool below.)
	a call wakes the workers even for a very small job, so it costs tens of microseconds (about 1 microsecond for the pool of the OS).
	the workers are not joined (they are terminated by the OS at exit).
	the module of this code is pinned before the first worker is created (GetModuleHandleEx with GET_MODULE_HANDLE_EX_FLAG_PIN),
	so a DLL which contains the pool remains loaded after FreeLibrary until the process exits and the workers never run unloaded code.
	if the module can not be pinned, then no worker is created (the threads are created and joined by each call).
*/
namespace pool {

const size_t maxWorkerN = 1024;
SRWLOCK s_jobLock = SRWLOCK_INIT; // held by the caller of the running job
SRWLOCK s_lock = SRWLOCK_INIT; // for the variables below
CONDITION_VARIABLE s_cvDone = CONDITION_VARIABLE_INIT; // the caller waits for active == 0
CONDITION_VARIABLE s_cvWork[maxWorkerN]; // the worker i waits on cvWork[i] for a new job with i < jobWorkerN (initialized when the worker is created)
size_t s_workerN = 0;
size_t s_jobId = 0; // changed by each job (never 0 while a job is running)
size_t s_jobWorkerN = 0; // the workers 0, ..., jobWorkerN - 1 may join the job (0 if no job is running or all the tasks are taken)
size_t s_active = 0; // the number of the workers running the job
bool s_pinned = false; // the module of this code is pinned
// the job
Task s_task = 0;
void *s_arg = 0;
size_t s_n = 0;
size_t s_next = 0; // the shared counter of the next task

void takeTasks(Task task, void *arg, size_t n, size_t tid)
{
	for (;;) {
		const size_t i = cybozu::AtomicAdd(&s_next, size_t(1));
		if (i >= n) break;
		task(i, i + 1, tid, arg);
	}
}

DWORD WINAPI workerEntry(LPVOID p)
{
	const size_t tid = size_t(p); // the index of the worker
	size_t jobId = 0; // the last job which the worker joined
	AcquireSRWLockExclusive(&s_lock);
	for (;;) {
		// a worker joins a job at most once
		while (s_jobId == jobId || tid >= s_jobWorkerN) SleepConditionVariableSRW(&s_cvWork[tid], &s_lock, INFINITE, 0);
		jobId = s_jobId;
		s_active++;
		const Task task = s_task;
		void *const arg = s_arg;
		const size_t n = s_n;
		ReleaseSRWLockExclusive(&s_lock);
		takeTasks(task, arg, n, tid);
		AcquireSRWLockExclusive(&s_lock);
		if (--s_active == 0) WakeConditionVariable(&s_cvDone);
	}
}

// 2 <= nt <= n
RunResult run(Task task, void *arg, size_t n, size_t nt)
{
	if (!TryAcquireSRWLockExclusive(&s_jobLock)) return RunBusy;
	AcquireSRWLockExclusive(&s_lock);
	size_t k = nt - 1; // the number of the workers of this job
	if (k > maxWorkerN) k = maxWorkerN;
	if (!s_pinned && s_workerN < k) {
		// pin the module (exe or DLL) of this code before the first worker is created; no worker if it fails
		HMODULE mod;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void*)workerEntry, &mod)) {
			s_pinned = true;
		} else {
			k = 0;
		}
	}
	while (s_workerN < k) {
		InitializeConditionVariable(&s_cvWork[s_workerN]);
		HANDLE h = CreateThread(0, 0, workerEntry, (LPVOID)s_workerN, 0, 0);
		if (h == 0) break;
		CloseHandle(h);
		s_workerN++;
	}
	if (k > s_workerN) k = s_workerN;
	if (k == 0) {
		ReleaseSRWLockExclusive(&s_lock);
		ReleaseSRWLockExclusive(&s_jobLock);
		return RunNoWorker;
	}
	s_task = task;
	s_arg = arg;
	s_n = n;
	s_next = 0;
	if (++s_jobId == 0) s_jobId = 1;
	s_jobWorkerN = k;
	s_active = 0;
	ReleaseSRWLockExclusive(&s_lock);
	for (size_t i = 0; i < k; i++) WakeConditionVariable(&s_cvWork[i]);
	// the caller is the thread k (the workers are 0, ..., k - 1)
	takeTasks(task, arg, n, k);
	AcquireSRWLockExclusive(&s_lock);
	// all the tasks are taken, so the workers which have not started yet are not needed
	s_jobWorkerN = 0;
	while (s_active > 0) SleepConditionVariableSRW(&s_cvDone, &s_lock, INFINITE, 0);
	ReleaseSRWLockExclusive(&s_lock);
	ReleaseSRWLockExclusive(&s_jobLock);
	return RunDone;
}

} // pool
#endif

#if MCL_THREAD_POOL == 2 && defined(_WIN32)
/*
	the thread pool of parallelFor (Windows, MCL_THREAD_POOL == 2: the pool of the OS):
	the job is submitted nt - 1 times to the default thread pool of the process (CreateThreadpoolWork, Vista or later).
	the library owns no thread (the idle threads belong to the OS), so nothing remains when the DLL is unloaded and nothing is done at exit.
	the job is on the stack of the caller, so the calls from several threads run at the same time.
*/
namespace pool {

struct Job {
	Task task;
	void *arg;
	size_t n;
	size_t next; // the shared counter of the next task
	size_t tid; // the shared counter of the thread id of the callbacks
};

void takeTasks(Job& job, size_t tid)
{
	for (;;) {
		const size_t i = cybozu::AtomicAdd(&job.next, size_t(1));
		if (i >= job.n) break;
		job.task(i, i + 1, tid, job.arg);
	}
}

VOID CALLBACK callback(PTP_CALLBACK_INSTANCE, PVOID p, PTP_WORK)
{
	Job& job = *(Job*)p;
	takeTasks(job, cybozu::AtomicAdd(&job.tid, size_t(1)));
}

// RunNoWorker if the work object is not created (2 <= nt <= n)
RunResult run(Task task, void *arg, size_t n, size_t nt)
{
	Job job;
	job.task = task;
	job.arg = arg;
	job.n = n;
	job.next = 0;
	job.tid = 0;
	PTP_WORK work = CreateThreadpoolWork(callback, &job, 0);
	if (work == 0) return RunNoWorker;
	const size_t k = nt - 1; // the number of the callbacks (tid = 0, ..., k - 1)
	for (size_t i = 0; i < k; i++) SubmitThreadpoolWork(work);
	// the caller is the thread k
	takeTasks(job, k);
	// all the tasks are taken, so the callbacks which have not started yet are canceled
	WaitForThreadpoolWorkCallbacks(work, TRUE);
	CloseThreadpoolWork(work);
	return RunDone;
}

} // pool
#endif

} // anonymous namespace

/*
	call task(i, i + 1, tid, arg) for i = 0, ..., n - 1 by at most nt threads (0 <= tid < nt, the caller is one of them)
	task(0, n, 0, arg) is called if nt <= 1 or n = 1, or if the pool is running another job (MCL_THREAD_POOL = 1)
*/
static inline void parallelFor(Task task, void *arg, size_t n, size_t nt)
{
	if (n == 0) return;
	if (nt > n) nt = n;
	if (nt <= 1) {
		task(0, n, 0, arg);
		return;
	}
#if MCL_THREAD_POOL != 0
	switch (pool::run(task, arg, n, nt)) {
	case RunDone:
		return;
	case RunBusy:
		task(0, n, 0, arg);
		return;
	default:
		break;
	}
#endif
	parallelForThreadSpawn(task, arg, n, nt);
}

} } // mcl::threadpool
