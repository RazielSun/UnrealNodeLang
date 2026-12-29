// Copyright (c) 2026 Aleksandr Kardakov. Licensed under the MIT License. See LICENSE.

#pragma once

#include "CoreMinimal.h"

#include "HAL/MemoryBase.h"
#include "HAL/PlatformAtomics.h"
#include "HAL/PlatformTLS.h"

#include <atomic>

#if WITH_AUTOMATION_TESTS

namespace NodeLangTest
{
	/** Counts allocations made by ONE thread (the one that opened the window) and forwards everything to the live allocator.
	 *  Shape follows the engine's own proxies: chained over UE::Private::GMalloc with a compare-exchange, never destroyed,
	 *  so a thread still inside a forwarding call after End() stays safe. */
	class FNodeLangCountingMalloc final : public FMalloc
	{
	public:
		FMalloc* Inner = nullptr;
		std::atomic<uint32> CountedThread{0};
		std::atomic<uint64> Allocations{0};

		bool Counts() const { return FPlatformTLS::GetCurrentThreadId() == CountedThread.load(std::memory_order_relaxed); }
		void Bump() { if (Counts()) Allocations.fetch_add(1, std::memory_order_relaxed); }

		virtual void* Malloc(SIZE_T Size, uint32 Alignment) override { Bump(); return Inner->Malloc(Size, Alignment); }
		virtual void* TryMalloc(SIZE_T Size, uint32 Alignment) override { Bump(); return Inner->TryMalloc(Size, Alignment); }
		virtual void* MallocZeroed(SIZE_T Size, uint32 Alignment) override { Bump(); return Inner->MallocZeroed(Size, Alignment); }
		virtual void* TryMallocZeroed(SIZE_T Size, uint32 Alignment) override { Bump(); return Inner->TryMallocZeroed(Size, Alignment); }
		virtual void* Realloc(void* Ptr, SIZE_T NewSize, uint32 Alignment) override { Bump(); return Inner->Realloc(Ptr, NewSize, Alignment); }
		virtual void* TryRealloc(void* Ptr, SIZE_T NewSize, uint32 Alignment) override { Bump(); return Inner->TryRealloc(Ptr, NewSize, Alignment); }
		virtual void Free(void* Ptr) override { Inner->Free(Ptr); }
		virtual SIZE_T QuantizeSize(SIZE_T Count, uint32 Alignment) override { return Inner->QuantizeSize(Count, Alignment); }
		virtual bool GetAllocationSize(void* Original, SIZE_T& SizeOut) override { return Inner->GetAllocationSize(Original, SizeOut); }
		virtual void InitializeStatsMetadata() override { Inner->InitializeStatsMetadata(); }
		virtual void UpdateStats() override { Inner->UpdateStats(); }
		virtual void GetAllocatorStats(FGenericMemoryStats& OutStats) override { Inner->GetAllocatorStats(OutStats); }
		virtual void DumpAllocatorStats(class FOutputDevice& Ar) override { Inner->DumpAllocatorStats(Ar); }
		virtual bool IsInternallyThreadSafe() const override { return Inner->IsInternallyThreadSafe(); }
		virtual bool ValidateHeap() override { return Inner->ValidateHeap(); }
		virtual const TCHAR* GetDescriptiveName() override { return Inner->GetDescriptiveName(); }
		virtual void Trim(bool bTrimThreadCaches) override { Inner->Trim(bTrimThreadCaches); }
		virtual void SetupTLSCachesOnCurrentThread() override { Inner->SetupTLSCachesOnCurrentThread(); }
		virtual void MarkTLSCachesAsUsedOnCurrentThread() override { Inner->MarkTLSCachesAsUsedOnCurrentThread(); }
		virtual void MarkTLSCachesAsUnusedOnCurrentThread() override { Inner->MarkTLSCachesAsUnusedOnCurrentThread(); }
		virtual void ClearAndDisableTLSCachesOnCurrentThread() override { Inner->ClearAndDisableTLSCachesOnCurrentThread(); }
		virtual void OnMallocInitialized() override { Inner->OnMallocInitialized(); }
		virtual void OnPreFork() override { Inner->OnPreFork(); }
		virtual void OnPostFork() override { Inner->OnPostFork(); }
		virtual uint64 GetImmediatelyFreeableCachedMemorySize() const override { return Inner->GetImmediatelyFreeableCachedMemorySize(); }
		virtual uint64 GetTotalFreeCachedMemorySize() const override { return Inner->GetTotalFreeCachedMemorySize(); }
#if UE_ALLOW_EXEC_COMMANDS
		virtual bool Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override { return Inner->Exec(InWorld, Cmd, Ar); }
#endif
	};

	/** One window on the calling thread. Begin() returns false when the allocator chain could not be taken; windows never nest. */
	struct FNodeLangAllocWindow
	{
		static FNodeLangCountingMalloc& Proxy() { static FNodeLangCountingMalloc Instance; return Instance; }

		static bool Begin()
		{
			FNodeLangCountingMalloc& P = Proxy();
			if (UE::Private::GMalloc == &P) return false;
			FMalloc* Live = UE::Private::GMalloc;
			P.Inner = Live;
			P.Allocations.store(0, std::memory_order_relaxed);
			P.CountedThread.store(FPlatformTLS::GetCurrentThreadId(), std::memory_order_relaxed);
			return FPlatformAtomics::InterlockedCompareExchangePointer(reinterpret_cast<void**>(&UE::Private::GMalloc), &P, Live) == Live;
		}

		/** Restores the allocator and returns the number of allocations the calling thread made inside the window. */
		static uint64 End()
		{
			FNodeLangCountingMalloc& P = Proxy();
			FPlatformAtomics::InterlockedCompareExchangePointer(reinterpret_cast<void**>(&UE::Private::GMalloc), P.Inner, &P);
			return P.Allocations.load(std::memory_order_relaxed);
		}
	};
}

#endif
