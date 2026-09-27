Red Black Tree:
- pointer linked data structure
- reasons about node ownership, lifetimes, constant time pointer surgery in rotation and fixup
- memory management: sanitizers and valgrind to check correctness
- defend against frozen public API (struct layout, ownership contract, error-code discipline)
- written in C23
- Makefile must contain -Wall -Wextra -Werror and compile with gcc and make


Structure of Red-Black Tree:
- A node is either red or black
- The root is black
- Every leaf ends with NIL
- Red nodes cannot have red children
- Traversing down a path, every black node adds to the "black-height"
- Insertion can break the red-red : parent-child which needs Recoloring
- Recoloring flips colors but doesnt change pointers
- Rotation occurs in both insertion and deletion for different rules
- Deletion has rules based on number of children tied to the node

Insertion:
- Always the color red
- Insertion like a normal binary tree
- If parent is red, recolor

Recoloring:
- Case 1: The Uncle is red
    If both the Uncle and parent are red
    The parents become black
    The grandparent become red
        Recheck the root to ensure it is black
        Black parent and black children are acceptable
- Case 2: The Uncle is Black or NIL
    If the parent is red and uncle is black, rotations are required
    IF NODE, PARENT, GRANDPARENT IN STRAIGHT LINE
        Rotate grandparent to uncle
        Parent becomes black
        Grandparent becomes red
    IF NODE, PARENT, GRANDPARENT ARE ZIGZAG
        Rotate the parent to the new node
        Rotate the grandparent away from the new node
        New node becomes Black
        Grandparent becomes red
    Check root - if red, recolor to black

Rotation:
- Rotations are used when the parent is Red and the Uncle is Black
- Case 1: Left-Left line alignment
    One Right Rotation on the Grandparent
    Recolor:
        Parent becomes Black
        Grandparent becomes Red
- Case 2: Right-Right line alignment
    One Left Rotation on the grandparent
    Recolor:
        Parent becomes Black
        Grandparent becomes Red
- Case 3: Left-Right triangle Alignment
    One Left Rotation on the parent 
    One Right Rotation on the grandparent
    Recoloring:
        New Node becomes Black
        Grandparent becomes Red
- Case 4: Right-Left triangle Alignment
    One Right rotation on the parent
    One Left rotation on the grandparent
    Recoloring:
        New Node becomes Black
        Grandparent becomes Red

Deletion:
- Case 0: The Deleted Node or Child is Red
    Delete the node
    Replace it with the Child
    Recolor it to Black
- Case 1: The Sibling is Red
    (The double black node has a red sibling)
    Swap the colors of the parent and the sibling
    Rotate the parent towards the double black (Left is DB is left child, Right if DB is right child)
- Case 2: Sibling is Black and both siblings children are Black
    (The sibling is Black and the children are Black or NULL)
    Take away one Black from the double black
    Make the sibling Red
    Make the parent Black
- Case 3: Sibling is Black, sibling inner child is Red, outer child is Black
    (Inner child is whoever is closest to double black)
    Swap the colors of the sibling and its inner Red child
    Rotate the sibling from double black
- Case 4: Sibling is Black, siblings outer child is Red
    (The sibling is black and the outer child is red)
    Recolor Sibling to match Parent
    Recolor Parent to Black
    Recolor siblings outer child Black
    Rotate the parent towards double black






Mutation 1: Fault Allocation:
All allocations int rb_tree.c but go through rb_free wrappers.
All necessary implementations in fault_alloc.h
- The hardness of the program must run a fault sweep where some Nth allocation fails
- Failure can exist in middle states where some resources are available but others are not, thus failing allocation
- Either ownship eventually transfers into the tree or you must give it back
- Must test "Everything as it was":
    The tree still contains the same keys, values, size, and red-black relationships
    Nothing that belongs to the caller before the failed operations has quietly become the tree's problem, and nothing already owned by the tree has been lost
    Follows this pattern:
        find the key -> rb_malloc node -> rb_malloc key copy -> link in, recolor, rotate -> return 0
                            |                     |
                            v                     v
                        nothing aquired yet     rb_free the node
                            return -1              return -1
    Before the "link in, recolor, rotate" section is preparation, everything after is commiting the the tree so it has to garuntee that it is complete
There are some consequences of this type of allocation policy, 3 specifically:
1) Overwriting a node should not require an allocation, it should just free the existing value and replace it with the new value for the same key
2) No allocation during rb_delete because temporary allocations cannot be tested due to only returning 0 or -1 for absent
3) Partial success is not full success, in this case node allocation completes but key copying fails, this should fail the whole thing because if one thing fails it all falls apart.


