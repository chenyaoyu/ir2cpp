#include "GC/IrCardTable.h"
#include "Metadata/MetadataTypes.h"
#include "ThreadSafety/IrCriticalSection.h"

FIrCardTable::FIrCardTable()
    : bInitialized(false)
    , MarkDirtyCount(0)
    , ClearDirtyCount(0)
    , QueryCount(0)
{
}

FIrCardTable::~FIrCardTable()
{
    Shutdown();
}

bool FIrCardTable::Initialize()
{
    FIrScopeLock Lock(CardTableLock);
    CardTable.Empty();
    bInitialized = true;
    MarkDirtyCount = 0;
    ClearDirtyCount = 0;
    QueryCount = 0;
    return true;
}

void FIrCardTable::Shutdown()
{
    FIrScopeLock Lock(CardTableLock);
    CardTable.Empty();
    bInitialized = false;
}

uintptr_t FIrCardTable::GetCardStart(void* Address)
{
    /* 通过按位与掩码将地址对齐到卡起始地址
     * 前提：CARD_SIZE 必须是 2 的幂，掩码才有效 */
    return reinterpret_cast<uintptr_t>(Address) & CARD_MASK;
}

int32 FIrCardTable::CalcCardCount(void* StartAddr, void* EndAddr)
{
    if (!StartAddr || !EndAddr)
    {
        return 0;
    }

    uintptr_t Start = reinterpret_cast<uintptr_t>(StartAddr);
    uintptr_t End = reinterpret_cast<uintptr_t>(EndAddr);
    if (End <= Start)
    {
        return 0;
    }

    /* 计算地址范围覆盖的卡数量（向上取整） */
    uintptr_t StartCard = Start & CARD_MASK;
    uintptr_t EndCard = (End + CARD_SIZE - 1) & CARD_MASK;
    return static_cast<int32>((EndCard - StartCard) / CARD_SIZE);
}

void FIrCardTable::MarkCardDirty(void* Address)
{
    if (!Address || !bInitialized)
    {
        return;
    }

    uintptr_t CardStart = GetCardStart(Address);

    FIrScopeLock Lock(CardTableLock);
    /* 使用 Add 覆盖已存在的条目，确保脏标记为 1 */
    CardTable.Add(CardStart, 1);
    ++MarkDirtyCount;
}

bool FIrCardTable::IsCardDirty(void* Address) const
{
    if (!Address || !bInitialized)
    {
        return false;
    }

    uintptr_t CardStart = GetCardStart(Address);

    FIrScopeLock Lock(CardTableLock);
    ++QueryCount;
    const uint8* Found = CardTable.Find(CardStart);
    return (Found != nullptr && *Found != 0);
}

void FIrCardTable::MarkObjectDirty(UIrObject* Object, int32 ObjectSize)
{
    if (!Object || !bInitialized || ObjectSize <= 0)
    {
        return;
    }

    /* 计算对象覆盖的地址范围 */
    uint8* ObjStart = reinterpret_cast<uint8*>(Object);
    uint8* ObjEnd = ObjStart + ObjectSize;

    /* 遍历对象覆盖的所有卡，标记为脏
     * 参考 BoehmGC 的 mark_object_dirty 实现 */
    uintptr_t CardStart = GetCardStart(ObjStart);
    uintptr_t EndAddr = reinterpret_cast<uintptr_t>(ObjEnd);

    FIrScopeLock Lock(CardTableLock);
    while (CardStart < EndAddr)
    {
        CardTable.Add(CardStart, 1);
        ++MarkDirtyCount;
        CardStart += CARD_SIZE;
    }
}

TArray<uintptr_t> FIrCardTable::GetDirtyCards() const
{
    FIrScopeLock Lock(CardTableLock);
    TArray<uintptr_t> DirtyCards;
    DirtyCards.Reserve(CardTable.Num());

    for (const auto& Pair : CardTable)
    {
        if (Pair.Value != 0)
        {
            DirtyCards.Add(Pair.Key);
        }
    }

    return DirtyCards;
}

int32 FIrCardTable::ClearAllDirtyCards()
{
    FIrScopeLock Lock(CardTableLock);
    int32 ClearedCount = 0;

    /* 统计脏卡数量（值为非 0 的条目） */
    for (const auto& Pair : CardTable)
    {
        if (Pair.Value != 0)
        {
            ++ClearedCount;
        }
    }

    CardTable.Empty();
    ClearDirtyCount += ClearedCount;
    return ClearedCount;
}

void FIrCardTable::ClearCard(void* Address)
{
    if (!Address || !bInitialized)
    {
        return;
    }

    uintptr_t CardStart = GetCardStart(Address);

    FIrScopeLock Lock(CardTableLock);
    CardTable.Remove(CardStart);
}

int32 FIrCardTable::GetDirtyCardCount() const
{
    FIrScopeLock Lock(CardTableLock);
    int32 Count = 0;
    for (const auto& Pair : CardTable)
    {
        if (Pair.Value != 0)
        {
            ++Count;
        }
    }
    return Count;
}

bool FIrCardTable::HasDirtyCardInRange(void* StartAddr, void* EndAddr) const
{
    if (!StartAddr || !EndAddr || !bInitialized)
    {
        return false;
    }

    uintptr_t Start = reinterpret_cast<uintptr_t>(StartAddr) & CARD_MASK;
    uintptr_t End = reinterpret_cast<uintptr_t>(EndAddr);

    FIrScopeLock Lock(CardTableLock);
    ++QueryCount;

    /* 遍历范围内的所有卡，检查是否有脏卡 */
    uintptr_t CardAddr = Start;
    while (CardAddr < End)
    {
        const uint8* Found = CardTable.Find(CardAddr);
        if (Found != nullptr && *Found != 0)
        {
            return true;
        }
        CardAddr += CARD_SIZE;
    }

    return false;
}

FString FIrCardTable::GetStatsReport() const
{
    FIrScopeLock Lock(CardTableLock);
    /* 修复 P1-4：直接计算脏卡数量，避免调用 GetDirtyCardCount 导致递归加锁 */
    int32 DirtyCount = 0;
    for (const auto& Pair : CardTable)
    {
        if (Pair.Value != 0)
        {
            ++DirtyCount;
        }
    }
    FString Report;
    Report += TEXT("CardTable Stats:\n");
    Report += FString::Printf(TEXT("  Card Size: %d bytes\n"), CARD_SIZE);
    Report += FString::Printf(TEXT("  Dirty Cards: %d\n"), DirtyCount);
    Report += FString::Printf(TEXT("  Total Mark Dirty Count: %lld\n"), static_cast<int64>(MarkDirtyCount));
    Report += FString::Printf(TEXT("  Total Clear Dirty Count: %lld\n"), static_cast<int64>(ClearDirtyCount));
    Report += FString::Printf(TEXT("  Total Query Count: %lld\n"), static_cast<int64>(QueryCount));
    return Report;
}
