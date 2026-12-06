/* slus.h's g_CurrentActor view as an lvalue: the same loads and stores (cmake/unit_fixes.toml). */
#undef g_CurrentActor
#define g_CurrentActor (*(u8**)&g_CurrentActor)
