// SPDX-License-Identifier: GPL-3.0-or-later
extern int guest_catch(id object, volatile unsigned* count);
extern id objc_alloc_init(Class cls);
extern Class objc_getClass(const char* name);
extern void objc_release(id object);

int main(void)
{
    id object = objc_alloc_init(objc_getClass("NSObject"));
    if (!object)
    {
        return 3;
    }
    volatile unsigned count = 0;
    int status = guest_catch(object, &count);
    objc_release(object);
    return count == 1 ? status : 4;
}
