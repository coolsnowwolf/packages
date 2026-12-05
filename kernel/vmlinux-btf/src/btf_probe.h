#ifndef SHADOW_BTF_PROBE_H
#define SHADOW_BTF_PROBE_H

#include <linux/kconfig.h>

#if IS_ENABLED(CONFIG_RANDSTRUCT) || IS_ENABLED(CONFIG_GCC_PLUGIN_RANDSTRUCT) || \
    IS_ENABLED(CONFIG_RANDSTRUCT_FULL) || IS_ENABLED(CONFIG_RANDSTRUCT_PERFORMANCE)
#error "RANDSTRUCT layouts require the original kernel build plugin and seed"
#endif

#ifndef KBUILD_MODNAME
#define KBUILD_MODNAME "shadow_btf"
#endif
#ifndef KBUILD_BASENAME
#define KBUILD_BASENAME "shadow_btf"
#endif

#include <linux/types.h>

#define BTF_KEEP(name, type) \
	static type * __attribute__((used, section(".discard.btf_keep"))) \
		__btf_keep_##name; \
	static const unsigned long __btf_size_##name __attribute__((used)) = sizeof(type)

#endif
