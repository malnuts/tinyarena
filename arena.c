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
	/* alloc'ing Huge pages (MAP_HUGETLB) reduces TLB (translation lookaside buffer) misses*/
	u64 page_size = 8; // 1 GiB
	cap = AlignPow2(cap + sizeof(Arena), page_size);
	printf("%s %lu\n", __PRETTY_FUNCTION__, cap);
	Arena *arena = (Arena*)malloc(cap);
	if (!arena) {
		return NULL;
	}

	arena->current = arena;
	arena->prev = NULL;
	arena->res = cap;
	arena->cmt = cap;
	arena->pos = sizeof(Arena);
	arena->align = 0;

	return arena;
}

void ArenaRelease(Arena *arena){
	if(!arena) return;

	Arena *current = arena->current;
	while(current){
		Arena *prev = current->prev;
		free(current);

		printf("%s\n", __PRETTY_FUNCTION__);
		current = prev;
	}
}

void ArenaSetAutoAlign(Arena *arena, u64 align){
	if(arena)
		arena->align = align;
}

u64 ArenaPos(Arena *arena){
	if(arena){
		Arena *current = arena->current;
		return current->pos;
	}
	return -1; // TODO: shaggy
}

void *ArenaPushNoZero(Arena *arena, u64 size){ // arena param is a copy of an address
	if(arena){
		if(arena->current->pos + size > arena->current->cmt){
			printf("%s Allocating! %lu\n", __PRETTY_FUNCTION__, size);
			Arena *next = ArenaAlloc(size); // 1 GiB
			next->current = next;
			next->prev = arena->current;
			arena->current = next->current;
			assert(arena != arena->current);
		}

		printf("%s offset: %lu\n", __PRETTY_FUNCTION__, arena->current->pos);
		void *base = (u8*)arena->current + arena->current->pos;
		arena->current->pos += size;
		
		return base;
	}

	return NULL;
}

void *ArenaPushAligner(Arena *arena, u64 alignment){ // TODO: align address or data?	
	// this is stupid, f.ex. if we want to align at 64 with full 56 bytes committed, we alloc new arena with only just padding and no data :(
	// and we return address of begin of padding in ArenaPushNoZero :[, this is hilarious
	u8 *current_addr = (u8*)arena->current + arena->current->pos;
	u8 *aligned_addr = (u8*)AlignPow2((u64)current_addr, alignment);
	u64 padding = aligned_addr - current_addr;
	printf("%s padding:%lu\n", __PRETTY_FUNCTION__, padding);
	if(padding > 0){
		ArenaPushNoZero(arena, padding); // don't need the return address of padding offset
	}

	return (u8*)arena->current + arena->current->pos;
}

void *ArenaPush(Arena *arena, u64 size){
	if(arena){
		printf("%s %lu bytes\n", __PRETTY_FUNCTION__, size);
		void *base = ArenaPushNoZero(arena, size);
		memset(base, 0, size);
		return base;
	}

	return NULL;
}

void ArenaPopTo(Arena *arena, u64 pos){
	if(arena){
		if(arena->current->pos >= pos){ // TODO: pos shouldn't be < sizeof(Arena)
			printf("%s to %lu\n", __PRETTY_FUNCTION__, pos);
			arena->current->pos = pos;
		}
	}
	else printf("%s couldn't pop\n", __PRETTY_FUNCTION__, pos);
}

void ArenaPop(Arena *arena, u64 size){
	if(arena){
		if(arena->pos >= size)
			ArenaPopTo(arena, arena->pos - size);
	}
}

void ArenaClear(Arena *arena){
	ArenaPopTo(arena, sizeof(Arena));
}

