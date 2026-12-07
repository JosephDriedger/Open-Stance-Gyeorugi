// A hang reporter for headless runs. The engine's own hang detector is compiled out of editor builds, so a headless editor
// that stops ticking (a capture, a greybox check) just sits there with nothing in its log. With -OSHangDump=<seconds> on the
// command line, a thread watches the frame counter and, once the game thread has not finished a frame for that long, logs
// the game thread's call stack (once per hang) and flushes the log.

#include "CoreMinimal.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/ThreadManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceHang, Log, All);

namespace OpenStanceHangDump
{
	class FWatcher final : public FRunnable
	{
	public:
		explicit FWatcher(double InSeconds) : Seconds(InSeconds) {}

		virtual uint32 Run() override
		{
			uint64 LastFrame = GFrameCounter;
			double LastChange = FPlatformTime::Seconds();
			bool bReported = false;
			while (!bStop)
			{
				FPlatformProcess::Sleep(1.0f);
				const uint64 Frame = GFrameCounter;
				const double Now = FPlatformTime::Seconds();
				if (Frame != LastFrame)
				{
					LastFrame = Frame;
					LastChange = Now;
					bReported = false;
					continue;
				}
				if (!bReported && Now - LastChange > Seconds)
				{
					bReported = true;
					Report(Now - LastChange, Frame);
				}
			}
			return 0;
		}

		virtual void Stop() override { bStop = true; }

	private:
		static void DumpThread(uint32 ThreadId, const FString& Name, int32 MaxLines)
		{
			static constexpr int32 MaxFrames = 100;
			uint64 Stack[MaxFrames];
			const int32 Count = FPlatformStackWalk::CaptureThreadStackBackTrace(ThreadId, Stack, MaxFrames);
			UE_LOG(LogOpenStanceHang, Error, TEXT("HANG thread %u %s"), ThreadId, *Name);
			for (int32 Index = 0; Index < FMath::Min(Count, MaxLines); ++Index)
			{
				ANSICHAR Line[1024];
				Line[0] = '\0';
				FPlatformStackWalk::ProgramCounterToHumanReadableString(Index, Stack[Index], Line, sizeof(Line));
				UE_LOG(LogOpenStanceHang, Error, TEXT("HANG   %hs"), Line);
			}
		}

		void Report(double Stalled, uint64 Frame)
		{
			UE_LOG(LogOpenStanceHang, Error, TEXT("HANG: the game thread has not finished frame %llu for %.0f s; the stacks:"), Frame, Stalled);
			DumpThread(GGameThreadId, TEXT("GameThread"), 100);
			// The other engine threads, shortly (what the game thread waits on is usually a worker in the middle of a task).
			TArray<TPair<uint32, FString>> Threads;
			FThreadManager::Get().ForEachThread([&Threads](uint32 ThreadId, FRunnableThread* Thread)
			{
				Threads.Emplace(ThreadId, Thread ? Thread->GetThreadName() : FString());
			});
			for (const TPair<uint32, FString>& Thread : Threads)
			{
				if (Thread.Key != GGameThreadId && Thread.Key != FPlatformTLS::GetCurrentThreadId())
				{
					DumpThread(Thread.Key, Thread.Value, 22);
				}
			}
			GLog->Flush();
		}

		double Seconds;
		TAtomic<bool> bStop{ false };
	};

	static FWatcher* Watcher = nullptr;
	static FRunnableThread* Thread = nullptr;

	static void Start()
	{
		float Seconds = 0.0f;
		if (Thread || !FParse::Value(FCommandLine::Get(), TEXT("OSHangDump="), Seconds) || Seconds <= 0.0f)
		{
			return;
		}
		FPlatformStackWalk::InitStackWalking();
		Watcher = new FWatcher(Seconds);
		Thread = FRunnableThread::Create(Watcher, TEXT("OpenStanceHangDump"), 0, TPri_AboveNormal);
		UE_LOG(LogOpenStanceHang, Display, TEXT("Hang dump on: the game thread's stack is logged after %.0f s without a frame"), Seconds);
	}

	static struct FRegister
	{
		FRegister() { FCoreDelegates::GetOnPostEngineInit().AddStatic(&Start); }
	} Register;
}
