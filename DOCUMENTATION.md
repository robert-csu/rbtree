Go into the hw file and look for:
walkthrough
REFLECTION.md
PROMPTLOG.md

**M3 – parent pointers:** I used parent pointers because when I first built the rbtree in HW1, the node layout already included their memory, and insert_fixup, left_rotate and right_rotate already use them. rb_foreach reuses them for an O(1)-space in-order walk, so no extra memory is added. rb_destroy uses the rotation approach instead, so teardown doesn't depend on parent links being correct.
