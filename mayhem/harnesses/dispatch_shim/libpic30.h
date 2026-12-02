/* Host stand-in for XC16's <libpic30.h>: busy-wait delays take no time on the host. */
#ifndef PSLAB_HOST_LIBPIC30_H
#define PSLAB_HOST_LIBPIC30_H
#define __delay_ms(d) ((void)(d))
#define __delay_us(d) ((void)(d))
#endif
