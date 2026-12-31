#include <stddef.h>

#define TYPE(t) printf("%s size=%zu align=%zu\n", #t, sizeof(t), _Alignof(t))
#define FIELD(t, f) printf("%s.%s offset=%zu size=%zu\n", #t, #f, offsetof(t, f), sizeof(((t *)0)->f))
#define CONSTANT(c) printf("%s = %lld\n", #c, (long long)(c))
