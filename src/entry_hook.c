#ifndef ENTRY_HOOK_C
#define GETINFO
#include "entry_hook.h"

#ifndef ENTRY_HOOK_H
#define ENTRY_HOOK_H
	// INCLUDES, MACROS, TYPEDEFS, STRUCTS, UNIONS, ...
	#define WIN32_LEAN_AND_MEAN
	#include <windows.h>
	#include <stdio.h>
	#include <tchar.h>
	#include "asi_loader.h"
	
	#ifdef _WIN64
		#define ENTRY_PATCH_SIZE 12
	#else
		#define ENTRY_PATCH_SIZE 5
	#endif
#endif
#define FIVEHEAD
#include "entry_hook.h"

// VARIABLES, TABLES, FUNCTIONS, ...
VAR(BYTE entry_orig_bytes[ENTRY_PATCH_SIZE],);
VAR(BYTE *entry_point_addr,= NULL);
VAR(void (*entry_point_callback)(void),= NULL);

FH_STATIC(FUNC(void entry_point_trampoline(void),{
	DWORD old_protect;
	VirtualProtect(entry_point_addr, sizeof(entry_orig_bytes), PAGE_EXECUTE_READWRITE, &old_protect);
	memcpy(entry_point_addr, entry_orig_bytes, sizeof(entry_orig_bytes));
	VirtualProtect(entry_point_addr, sizeof(entry_orig_bytes), old_protect, &old_protect);
	FlushInstructionCache(GetCurrentProcess(), entry_point_addr, sizeof(entry_orig_bytes));
	
	entry_point_callback();
	
	((void (*)(void))entry_point_addr)();
}))

FUNC(void install_entry_point_hook(void (*callback)(void)),{
	BYTE *base = (BYTE *)GetModuleHandle(NULL);
	IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
	IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
	entry_point_addr = base + nt->OptionalHeader.AddressOfEntryPoint;
	
	entry_point_callback = callback;
	memcpy(entry_orig_bytes, entry_point_addr, sizeof(entry_orig_bytes));
	
	BYTE patch[ENTRY_PATCH_SIZE];
	#ifdef _WIN64
		void *target = (void *)entry_point_trampoline;
		patch[0] = 0x48;
		patch[1] = 0xB8;
		memcpy(patch + 2, &target, sizeof(target));
		patch[10] = 0xFF;
		patch[11] = 0xE0;
	#else
		patch[0] = 0xE9;
		*(DWORD *)(patch + 1) = (DWORD)((BYTE *)entry_point_trampoline - (entry_point_addr + sizeof(patch)));
	#endif
	
	DWORD old_protect;
	VirtualProtect(entry_point_addr, sizeof(patch), PAGE_EXECUTE_READWRITE, &old_protect);
	memcpy(entry_point_addr, patch, sizeof(patch));
	VirtualProtect(entry_point_addr, sizeof(patch), old_protect, &old_protect);
	FlushInstructionCache(GetCurrentProcess(), entry_point_addr, sizeof(patch));
})

#endif
