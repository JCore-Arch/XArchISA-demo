struct Inner { int a; int b; };
struct Outer { struct Inner in; int c; };
struct Node { int val; struct Node *next; };

int main(void) {
    struct Outer o;
    o.in.a = 1;
    o.in.b = 2;
    o.c = 3;
    struct Node n1;
    struct Node n2;
    n1.val = 10;
    n2.val = 20;
    n1.next = &n2;
    n2.next = 0;
    int s = o.in.a + o.in.b + o.c + n1.val + n1.next->val;
    return s + sizeof(struct Outer) + sizeof(struct Node);
}
