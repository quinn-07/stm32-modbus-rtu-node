/* ST's reset handler calls newlib's __libc_init_array. With our own startup
 * there is no crti.o to provide the optional pre-constructor hook. */
void _init(void)
{
}
