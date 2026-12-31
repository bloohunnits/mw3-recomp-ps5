# Puts a short way in front of LLVM's emutls.c: each thread's array found by its thread pointer (fs:16 on PS5; fs:0 is 0 there) instead of a call to
# pthread_getspecific for every variable. fast_tls.py <emutls.c>
import sys
p=sys.argv[1]; s=open(p).read()
a="void *__emutls_get_address(__emutls_control *control) {\n"; assert s.count(a)==1
s=s.replace(a,'''static void *slow_get_address(__emutls_control *control);
void *__emutls_get_address(__emutls_control *control) {
  if (!__atomic_load_n(&emutls_fast, __ATOMIC_RELAXED)) return slow_get_address(control);
  uintptr_t me = this_thread(), index = __atomic_load_n(&control->object.index, __ATOMIC_ACQUIRE);
  struct fast_slot *slot = fast_find(me);
  if (__builtin_expect(index && slot, 1)) {
    emutls_address_array *array = slot->array;
    if (array && index - 1 < array->size && array->data[index - 1]) return array->data[index - 1];
  }
  void *object = slow_get_address(control);
  if (!slot) slot = fast_claim(me);
  if (slot) slot->array = (emutls_address_array *)pthread_getspecific(emutls_pthread_key);
  return object;
}
static void *slow_get_address(__emutls_control *control) {
''')
s=s.replace('__attribute__((visibility("default"), weak))\n#endif\nstatic void *slow','#endif\nstatic void *slow')
a="static void emutls_key_destructor(void *ptr) {\n"; assert s.count(a)==1
s=s.replace(a,'''// A slot belongs to one live thread: only it reads or writes `array`, and it gives the slot back before its array can be freed.
struct fast_slot { uintptr_t owner; emutls_address_array *array; } __attribute__((aligned(64)));
static struct fast_slot fast_slots[1024];
#ifdef __aarch64__  // only for the stress test in the build container
static inline uintptr_t this_thread(void) { uintptr_t p; __asm__("mrs %0, tpidr_el0" : "=r"(p)); return p; }
#else
static inline uintptr_t this_thread(void) { uintptr_t p; __asm__("movq %%fs:16, %0" : "=r"(p)); return p; }
#endif
// 0 until the program has checked, on this machine, that the thread pointer is a different, steady value in each thread.
int emutls_fast = 0;
static inline unsigned fast_hash(uintptr_t t) { return (unsigned)((t * 0x9E3779B97F4A7C15ull) >> 54); }
static inline struct fast_slot *fast_find(uintptr_t t) {
  for (unsigned h = fast_hash(t), i = 0; i < 4; i++) {
    struct fast_slot *s = &fast_slots[(h + i) & 1023];
    if (__atomic_load_n(&s->owner, __ATOMIC_ACQUIRE) == t) return s;
  }
  return 0;
}
static struct fast_slot *fast_claim(uintptr_t t) {
  for (unsigned h = fast_hash(t), i = 0; i < 4; i++) {
    struct fast_slot *s = &fast_slots[(h + i) & 1023];
    uintptr_t none = 0;
    if (__atomic_compare_exchange_n(&s->owner, &none, t, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return s;
  }
  return 0;  // full: this thread keeps to the slow way
}
static void fast_release(uintptr_t t) {
  struct fast_slot *s = fast_find(t);
  if (s) { s->array = 0; __atomic_store_n(&s->owner, 0, __ATOMIC_RELEASE); }
}

static void emutls_key_destructor(void *ptr) {
  if (emutls_fast) fast_release(this_thread());
''')
open(p,'w').write(s)
