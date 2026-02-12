/* ===============================================================
==============================TODO================================
1. Virtual Memory vs malloc

  RAD Debugger:
  // Reserve large address space, commit on demand
  Arena *arena = ArenaAllocVirtual(GB(4));  // Reserve 4GB
  // Commits pages as needed

  Your implementation:
  // malloc-based, each chunk allocated separately
  Arena *arena = ArenaAlloc(page_size);

  RAD uses OS virtual memory (VirtualAlloc/mmap) to reserve large address spaces cheaply,
  committing physical pages only when needed.

  2. Scratch Arena Pattern

  RAD Debugger style:
  // Thread-local scratch arenas for temporary work
  Temp scratch = ScratchBegin(0, 0);
  // ... use scratch.arena for temp allocations ...
  ScratchEnd(scratch);  // Resets arena

  Your implementation:
  - No explicit scratch pattern
  - Manual save/restore with ArenaPos/ArenaPop

  3. Chunk Sizing

  RAD Debugger:
  - Large default chunks (64KB - 1GB)
  - Amortizes overhead across many allocations

  Your implementation:
  - Small chunks (grows by allocation size)
  - Higher overhead ratio

  4. Alignment Handling

  RAD Debugger:
  - Auto-alignment built into push (based on type size)
  - Explicit aligner for special cases

  Your implementation:
  - Manual alignment via ArenaPushAligner
  - No auto-alignment in ArenaPush

What Would Make It More RAD-Style?

  // 1. Larger default chunk size
  #define ARENA_DEFAULT_CHUNK_SIZE MB(64)

  // 2. Scratch pattern
  typedef struct Temp {
      Arena *arena;
      u64 pos;
  } Temp;

  Temp TempBegin(Arena *arena){
      return (Temp){arena, ArenaPos(arena)};
  }

  void TempEnd(Temp temp){
      ArenaPopTo(temp.arena, temp.pos);
  }

  // Usage:
  Temp scratch = TempBegin(arena);
  // ... temp allocations ...
  TempEnd(scratch);  // Auto-cleanup
 =================================================================*/




/*
https://www.rfleury.com/p/untangling-lifetimes-the-arena-allocator
https://nullprogram.com/blog/2023/09/27/
https://andreleite.com/posts/2025/nstl/virtual-memory-explained/
https://archive.ph/anjQh
https://gaultier.github.io/blog/tip_of_the_day_2.html
https://linuxvox.com/blog/any-way-to-reserve-but-not-commit-memory-in-linux/

posix_memalign: Allocates aligned memory but commits it immediately (no reservation).
brk/sbrk: Expands the heap but commits memory as it grows (no way to reserve without committing).
*/
#include "base.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct Arena Arena;

Arena *ArenaAlloc(u64 cap);
void ArenaRelease(Arena *arena);
void ArenaSetAutoAlign(Arena *arena, u64 align);

u64 ArenaPos(Arena *arena);

void *ArenaPushNoZero(Arena *arena, u64 size);
void *ArenaPushAligner(Arena *arena, u64 alignment);
void *ArenaPush(Arena *arena, u64 size);

void ArenaPopTo(Arena *arena, u64 pos);
void ArenaPop(Arena *arena, u64 size);
void ArenaClear(Arena *arena);

struct Arena{
	Arena *current;
	Arena *prev;
	u64 res;
	u64 cmt;
	u64 pos;
	u64 align;
};

Arena *ArenaAlloc(u64 cap){
	// u64 page_size = 1ull<<30; // 1 GiB
	/* alloc'ing Huge pages (MAP_HUGETLB) reduces TLB (translation lookaside buffer) misses + not portable*/
	u64 page_size = getpagesize();
	u64 res_size = AlignPow2Up(sizeof(Arena) + cap, GB(1)); // 1GiB

	Arena *arena = (Arena*)mmap(NULL, res_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (arena == MAP_FAILED){
		return NULL;
	}

	u64 init_cmt = AlignPow2Up(sizeof(Arena), page_size); // mprotect commits at page granularity
	mprotect(arena, init_cmt, PROT_READ | PROT_WRITE);

	arena->current = arena;
	arena->prev = NULL;
	arena->res = res_size;
	arena->cmt = init_cmt;
	arena->pos = sizeof(Arena);
	arena->align = 0;

	printf("%s cmt: %lu res: %lu pos: %lu\n", __PRETTY_FUNCTION__, init_cmt, res_size, arena->pos);

	return arena;
}

void ArenaRelease(Arena *arena){
	if(!arena) return;

	Arena *current = arena->current;
	while(current){
		Arena *prev = current->prev;
		printf("%s res: %lu\n", __PRETTY_FUNCTION__, current->res);
		munmap(current, current->res);
		current = prev;
  }
}

void ArenaSetAutoAlign(Arena *arena, u64 align){
	if(!arena) return;
	
	arena->align = align;
}

u64 ArenaPos(Arena *arena){
	if(!arena) return 0; // if no data, pos is at least sizeof(Arena)

	Arena *current = arena->current;
	return current->pos;
}

void *ArenaPushNoZero(Arena *arena, u64 size){ // arena param is a copy of an address
	if(!arena) return NULL;

	Arena *current = arena->current;
	if(current->pos + size > current->res){ // chaining arena
		Arena *new_arena = ArenaAlloc(size);
		new_arena->prev = current;
		arena->current = new_arena;

		current = new_arena;
	}

	if(current->pos + size > current->cmt){
		u64 page_size = (u64)getpagesize();
		u64 cmt_size = AlignPow2Up((current->pos + size) - current->cmt, page_size);

		void *commit_addr = (u8*)current + current->cmt;
		mprotect(commit_addr, cmt_size, PROT_READ | PROT_WRITE);
		current->cmt += cmt_size;

		printf("%s Pushing! %lu\n", __PRETTY_FUNCTION__, cmt_size);
	}

	printf("%s offset: %lu\n", __PRETTY_FUNCTION__, current->pos);
	void *base = (u8*)current + current->pos;
	current->pos += size;

	return base;
}

void *ArenaPushAligner(Arena *arena, u64 alignment){ // TODO: align address or data?	
	if(!arena) return NULL;

	// this is stupid, f.ex. if we want to align at 64 with full 56 bytes committed, we alloc new arena with only just padding and no data :(
	// and we return address of begin of padding in ArenaPushNoZero :[, this is hilarious
	Arena *current = arena->current;
	u8 *current_addr = (u8*)current + current->pos;
	u8 *aligned_addr = (u8*)AlignPow2Up((u64)current_addr, alignment);
	u64 padding = aligned_addr - current_addr;
	printf("%s padding:%lu\n", __PRETTY_FUNCTION__, padding);
	if(padding > 0){
		ArenaPushNoZero(arena, padding); // don't need the return address of padding offset
	}

	return (u8*)current + current->pos;
}

void *ArenaPush(Arena *arena, u64 size){
	if(!arena) return NULL;

	printf("%s %lu bytes\n", __PRETTY_FUNCTION__, size);
	void *base = ArenaPushNoZero(arena, size);
	memset(base, 0, size);
	return base;
}

void ArenaPopTo(Arena *arena, u64 pos){
	if(!arena) return;

	if(pos < sizeof(Arena))
		pos = sizeof(Arena);

	Arena *current = arena->current;
	if(pos < current->pos){
		u64 page_size = (u64)getpagesize();
		u64 size = AlignPow2Up(current->pos, page_size) - AlignPow2Up(pos, page_size);

		void *pop_addr = (u8*)current + AlignPow2Up(pos, page_size);
		madvise(pop_addr, size, MADV_DONTNEED);
		printf("%s pos: %lu, DONTNEED: %lu, cmt: %lu\n", __PRETTY_FUNCTION__, pos, size, current->cmt);

		current->pos = pos;
		current->cmt -= size;
	}
}

void ArenaPop(Arena *arena, u64 size){
	if(!arena) return;

	Arena *current = arena->current;
	if(current->pos >= size)
		ArenaPopTo(arena, current->pos - size);
}

void ArenaClear(Arena *arena){
	if(!arena) return;

	ArenaPopTo(arena, sizeof(Arena));
}

