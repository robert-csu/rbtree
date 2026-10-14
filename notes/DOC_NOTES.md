# Raw material for PROMPTLOG.md / REFLECTION.md / walkthrough
(Pulled from past Claude sessions, 2026-09-24 → 2026-10-13. Not a deliverable: `make zip` doesn't ship this file.)

---------------------------------------------------------------------
## 1. PROMPTLOG.md episode candidates (need 6–10)

Required slots:

**[Step 3] Plan you revised: M2 slab design (Oct 1 → Oct 4)**
- Prompt: you described the slab pool and asked about 3 decisions (alignment, header, pool_stats).
- What came back (Oct 1): Claude's plan *picked* for you: align to `max_align_t` (16), in-band header, keep separate
  counters for `free_objs` ("derived can never fail the invariant test").
- Your judgment: pushed back, "I need more context on the decisions to decide myself, not what you think."
  Got the tradeoff tables, then revised the plan to: **fixed 8** alignment (matches the handout), in-band header
  holding only `next`, LIFO stack, **lazy carving**, **derived** `free_objs`, **nil from the pool**.
- A second revision mid-implementation (Oct 5 ~02:50): you moved the **tree struct into the pool too** (kernel-style:
  `_Static_assert(sizeof(struct rbtree) <= sizeof(struct node))`). That changed the test numbers:
  `test_pool_fault_create_pooled` n==4 → n==3, slab-boundary test 83 → 82 fill keys.
- You also reverted your own over-reach: you'd changed `rb_create` itself to be pooled, then realized
  "rb_create and rb_create_pooled are different" and had it put back (M1 alloc-count tests depend on it).

**[Step 4] Rejected / oversized diff: Sep 27, M1 fault tests**
- Prompt: "fix them please" (about your test code in fault_alloc.c).
- What came back: Claude moved your tests into a new `fault_tests.h`, **rewrote fault_alloc.c as the injector**,
  edited the Makefile + both test runners, then made an SVG nobody asked for.
- Your judgment: rejected: "Remove everything you did to fault_alloc.c, that was unauthorized... you are here to
  guide me." Kept fault_tests.h / Makefile / runner wiring, deleted the SVG, wrote the injector yourself.
  (This is where the "guide, don't write" rule came from.)
- Backup example (Oct 5 01:02): Claude rewrote all of `pool_tests.h` from a stale read and **wiped your
  `test_pool_fault_insert_slab_boundary`** back to `/* TODO */`. You caught it; it was restored from VS Code local
  history. Claude's fix: targeted edits only, re-read before writing.

**[Step 5] Tool-output debugging loop: M3 stack test that couldn't go red (Oct 6 00:46–01:09)**
- Stack test reported `small=6312 big=6312 diff=0` on code that was **still recursive** → green when it should be red.
- You said "the reason it's green is there's no recursion in my code"; Claude showed the file on disk still recursed
  (`destroy_node`/`foreach_node` at rbtree.c:102-109, 401-413); your rewrite was unsaved. You conceded.
- Root cause from a probe: an *empty* thread already touches ~6.3 KB (glibc thread start/exit), hiding ~1 KB of recursion.
- Fix: paint/scan only inside `m3_worker` below `__builtin_frame_address(0) - 256`. Margin tuning: 0 → segfault,
  1024 → masks the gap, 256 works.
- Next run: `malloc diff=656, pooled diff=720` → real red. 2 other failures were your bug: foreach/destroy were inside
  `if (job->stack_low)`, so the NULL-stack test did nothing. After the rewrite: diff 64 / 0 → green.
- Other loop you could use instead: M2 crash (Oct 5 03:20–03:25): `free(): double free` in `rb_destroy`
  (`rb_free(t->root)` should be `rb_free(t)`), then a segfault in `rb_find` traced with gdb to destroy-style code
  inside `rb_delete` (freed nil + tree on every delete).

**[Step 7] Review finding you triaged: pick one**
- (a) ASan stack-diff failure (Oct 6 01:27): plain build passes, `make asan` diff 448/704. Claude gave options
  A (skip diff check under ASan), B (raise limit to 1024), C (`quarantine_size_mb=0`), D (leave failing).
  You: "D is not acceptable." Took A, because B lets recursion through and C weakens ASan's use-after-free detection.
  Follow-on: valgrind reported 14272 errors, all from `paint`/`scan` → `RUNNING_ON_VALGRIND` skip with `__has_include`.
  You worried about touching the header for the grader; resolved: only `include/rbtree.h` is frozen.
- (b) pool.c review (Oct 5 02:28): 2 findings: missing round-up to 8, and `per_slab == 0` for objects > 4088
  (carve_left wraps to SIZE_MAX). You asked "why can't I check obj_size before using it?" → moved the check
  *before* `rb_malloc` (nothing to free, avoids overflow when rounding). Also "fix #2" only (duplicate carve code).
- (c) M1 review (Oct 1): 5 items: two fault injectors (`__wrap_malloc` still live), notes vs code alloc order,
  inconsistent NULL-value handling, snapshot doesn't compare colors/shape, build/ tracked in git.

Extra episodes to reach 6–10:
- **M3 algorithm choice** (Oct 5 04:05–04:26 and 16:34): Claude offered a post-order parent-pointer destroy as an
  alternative; you kept **rotation for destroy** and **parent-walk for foreach**. Reason in DOCUMENTATION.md.
- **"Make it bigggg"** (Oct 5 04:38): you wanted a tree big enough to overflow 64 KB. Claude: impossible, since height
  ≤ 2·log₂(n+1) and 32–48 B/frame means ~10²⁰⁵ nodes. That's why the test **measures stack growth** instead of waiting
  for a crash.
- **Claude used a stale Makefile** (Oct 5 02:56): said `<pool.h>` needs `-Isrc`; you: "it's already in the make file." Claude was wrong.
- **M4 decision** (Oct 13): you worried COW would overhaul your graded M3 design. Claude: foreach's parent climb is the real
  conflict (shared nodes have 2 parents); destroy could stay. Advice: freeze M3 in git first, try M4 on a branch.
- **"everything should go through the pool"** (Oct 5 02:49): Claude pushed back with a table (keys are
  variable-size, pool/slab structs bootstrap from rb_malloc); you chose kernel-style tree-in-pool.

---------------------------------------------------------------------
## 2. REFLECTION.md material

**pool_stats definitions (pool.c)**
- `slabs` = `nslabs`, slabs ever grown (never shrinks; no slab is returned before destroy).
- `live` = slots handed out by `pool_alloc` and not yet `pool_free`d. In a pooled tree: `rb_size + 2`
  (nil + the tree struct both live in the pool).
- `free_objs` = **derived**: `nslabs * per_slab - live` (free-list length + uncarved slots).
- Be honest: derived ⇒ `live + free_objs == slabs*per` holds by construction. Claude warned about this twice.
  What actually catches bugs in the stress test: `live == n`, slabs grow only when free was 0, and per-object
  tag bytes (catch overlapping slots).

**Slab header / alignment decisions**
- Fixed 8-byte alignment (handout shows it). `slot = round_up(max(obj_size, 8), 8)` → 48 B for a node.
- In-band header = just `struct slab *next` (8 B). Layout: `[hdr 8][85 × 48][slack 8]` = 4096.
- Why in-band: one `rb_malloc` per slab = one failure point for the fault sweep; out-of-band adds a partial-failure
  state. Costs 0 objects at 48 B ((4096−8)/48 = 85, same as no header).
- `_Static_assert(alignof(struct node) <= 8)` guards the assumption.
- Free list = LIFO stack inside dead slots, no side table. Lazy carving: strictly O(1), only the newest slab has uncarved slots.
- `pool_create` rejects `obj_size > 4088` **before** allocating.

**Poisoning rationale**
- Reusing a slot inside a slab hides use-after-free from ASan (the slab is still a live malloc block).
- `pool_free` writes 0xDD over bytes `[8, slot_size)`; bytes 0–7 hold `next`. `pool_alloc` checks them on pop and
  `abort()`s if they changed. Both are `#ifndef NDEBUG` (NDEBUG build = no poison, no check).
- LIFO caveat: a freed slot is handed out again soon, so the poison doesn't last long → that's why the check
  runs at alloc time. FIFO would keep the poison longer (like ASan quarantine), at the cost of a tail pointer.
- Lazy carving means fresh slots are never checked (they were never poisoned).

**Slab comparison (Section 8):** nothing in the transcripts measures malloc vs pooled **timing**. You still
need to run a benchmark for this. What you do have: alloc counts. Pooled insert = 1 `rb_malloc` (key only) vs 2,
except at a slab boundary (2). `rb_create_pooled` = 2 allocs (pool + slab), plain = 2 (nil + tree).
**COW comparison:** M4 not attempted (or say so if you skip it).

**Where the agent was least reliable**
- Overstepping: wrote code when asked to "fix" (Sep 27), whole-file rewrite clobbered your test (Oct 5).
- Stale reads: Makefile `-Isrc` claim; reviewing an unsaved/old file version more than once.
- Its own test design was wrong: the first stack measurement could never go red.

**Most reliable:** compiler/sanitizer triage (grouping 40 errors into root causes), gdb on crashes, sizing math
(85/slab, frame sizes via `-fstack-usage`, RB height bounds), and laying out tradeoff tables.

**Bug it introduced that you caught:** the `pool_tests.h` overwrite (TODO reappeared, restored from local
history). Or the unauthorized fault_alloc.c rewrite.

**Million-node note:** `M3_N` is 10⁶ in all three targets, including `make memcheck` (~1 min), so there's no
"ran at 10k" disclaimer needed. The fuzzer runs 20000 iterations under memcheck vs 100000 normally; that's a
separate setting.

---------------------------------------------------------------------
## 3. Walkthrough prep (check against your submitted code)

**Function names:** `node_alloc`, `node_free`, `rb_create`, `rb_create_pooled`, `destroy_node`, `rb_destroy`,
`left_rotate`, `right_rotate`, `insert_fixup`, `transplant`, `tree_minimum`, `delete_fixup`, `foreach_node`,
`validate_node`; pool.c: `pool_create`, `create_new_slab_to_alloc`, `poison_check`, `pool_alloc`, `pool_free`,
`pool_stats`, `pool_destroy`; tests: `fault_alloc_arm/disarm/total`, `take_snapshot`, `assert_matches_snapshot`,
`build_fault_tree`, `set_tree_mode`/`g_create`, `m3_worker`, `run_on_small_stack`, `measure_stack_use`, `paint`, `scan`.

**What frees what on failure**
- `rb_insert`: key copy is alloc #1, node #2. Node fails → `rb_free(keycopy)`, return -1, caller keeps `value`.
- `rb_create_pooled`: pool fails → NULL. nil fails → `pool_destroy(pool)`. Tree fails → `pool_destroy(pool)`
  (frees the slab holding nil). No `pool_free` needed first: destroy frees slabs wholesale.
- `create_new_slab_to_alloc`: `rb_malloc` fails → return NULL **before** touching pool fields.

**Why the teardown loops can't run forever**
- `destroy_node` (rotate-to-vine): each rotation turns one left link into a right link, and nothing creates
  left links, so there are ≤ n rotations. Each free removes a node. (nodes + left links) strictly decreases.
  It never reads `parent`, so a bad parent link can't loop it.
- `pool_destroy`: the slab list is finite and acyclic (only ever push-front); it advances `pool->slabs` before `rb_free`.
- `rb_foreach` climb: stops at nil because root->parent == nil; each step goes strictly up.
- Fault sweeps: stop at the first success, guarded by `CHECK(n < 10)`.

**Where M3 traversal state lives / why O(1):** locals only (`n`, `left`, `next` in destroy; `n`, `parent` in
foreach). Parent pointers were already in the 48-B node for insert/delete fixups, so no new per-node memory.

**Open issues worth fixing before you submit (they could come up in questions)**
- `destroy_node(t, n)` overwrites its parameter with `n = t->root` (flagged Oct 6; still there).
- Pooled `rb_destroy` still `node_free`s every node (poison + push) before `pool_destroy`. That isn't the
  "wholesale" release you described (flagged 3×, optional). Be ready to say why, or change it.
- `rb_create_pooled` uses early returns, not the goto-cleanup your CLAUDE.md asks for.
- `make memcheck` right after `make asan` fails (stale ASan binaries). Make `memcheck: clean all`.
- Not a git repo yet, but `make zip` ships `.git` and CLAUDE.md wants "M<n>:" commits. Run `git init` + commit.
- REFLECTION.md and PROMPTLOG.md don't exist yet; `make zip` lists both, so it will fail without them.
