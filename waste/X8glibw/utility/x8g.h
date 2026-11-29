/*

  x8g.h
  
  Xpress 8bit Graphics Library
  
  Copyright (c) 2026, xavier194152@aol.com
  Copyright (c) 2011, olikraus@gmail.com
  All rights reserved.

  Redistribution and use in source and binary forms, with or without modification, 
  are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright notice, this list 
    of conditions and the following disclaimer.
    
  * Redistributions in binary form must reproduce the above copyright notice, this 
    list of conditions and the following disclaimer in the documentation and/or other 
    materials provided with the distribution.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND 
  CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, 
  INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF 
  MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE 
  DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR 
  CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, 
  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT 
  NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; 
  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER 
  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, 
  STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) 
  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF 
  ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.  
  
*/

#ifndef _U8G_H
#define _U8G_H


/* uncomment the following line to support displays larger than 240x240 */
//#define X8G_16BIT 1

/* comment the following line to generate more compact but interrupt unsafe code */
//#define X8G_INTERRUPT_SAFE 1

#include <stddef.h>

#ifdef __18CXX
typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef signed short int16_t;
#else
#include <stdint.h>
#endif

#if defined(__AVR__)
#include <avr/pgmspace.h>
#endif 

//  use the com interface directly on any systems which are not AVR or ARDUINO
#if defined(__AVR__) || defined(ARDUINO)
#define U8G_WITH_PINLIST
#endif
#define U8G_WITH_PINLIST




/*===============================================================*/
#ifdef __GNUC__
  #define X8G_NOINLINE __attribute__((noinline))
  #define X8G_PURE  __attribute__ ((pure))
  #define X8G_NOCOMMON __attribute__ ((nocommon))
  #define X8G_PSECTION(name) __attribute__ ((section (name)))
  #if defined(__MSPGCC__)
    /* mspgcc does not have .progmem sections. Use -fdata-sections. */
    #define X8G_FONT_PROGMEM
  #endif
  #if defined(__AVR__)
    #define X8G_FONT_PROGMEM X8G_PSECTION(".progmem.x8g_flib")
  #endif
#else
  #define X8G_NOINLINE
  #define X8G_PURE
  #define X8G_NOCOMMON
  #define X8G_PSECTION(name)
  #define X8G_FONT_PROGMEM
#endif

#ifndef U8G_FONT_SECTION
  #define U8G_FONT_SECTION(name)
#endif

/* uncomment the following line to support displays larger than 240x240 */
//#define U8G_16BIT 1

/* comment the following line to generate more compact but interrupt unsafe code */


/*===============================================================*/
//PROGMEM typedef
// x8g_pgm_uint8_t, x8g_pgm_read(adr), and x8g_PSTR(s)
//
#if defined(__AVR__)
  #define X8G_PROGMEM U8G_SECTION(".progmem.x8g_dlib")
  typedef uint8_t PROGMEM x8g_pgm_uint8_t;
  //typedef uint8_t x8g_fntpgm_uint8_t;
  #define x8g_pgm_read(adr) pgm_read_byte_near(adr)
  #define X8G_PSTR(s) ((x8g_pgm_uint8_t *)PSTR(s))
#else
  #define X8G_PROGMEM
  #define PROGMEM
  typedef uint8_t x8g_pgm_uint8_t;
  //typedef uint8_t x8g_fntpgm_uint8_t;
  #define x8g_pgm_read(adr) (*(const x8g_pgm_uint8_t *)(adr)) 
  #define X8G_PSTR(s) ((x8g_pgm_uint8_t *)(s))
#endif


/*===============================================================*/
/* interrupt safe code */
//NEVER disable hardware interrupt. WE DONT TOUCH THAT HERE
//#if defined(U8G_INTERRUPT_SAFE)
//  #if defined(__AVR__)
//extern uint8_t global_SREG_backup;	/* u8g_state.c */
//    #define U8G_ATOMIC_START()		do { global_SREG_backup = SREG; cli(); } while(0)
//    #define U8G_ATOMIC_END()			SREG = global_SREG_backup
//    #define U8G_ATOMIC_OR(ptr, val) 	do { uint8_t tmpSREG = SREG; cli(); (*(ptr) |= (val)); SREG = tmpSREG; } while(0)
//    #define U8G_ATOMIC_AND(ptr, val) 	do { uint8_t tmpSREG = SREG; cli(); (*(ptr) &= (val)); SREG = tmpSREG; } while(0)
//  #else
//    #define U8G_ATOMIC_OR(ptr, val) (*(ptr) |= (val))
//    #define U8G_ATOMIC_AND(ptr, val) (*(ptr) &= (val))
//    #define U8G_ATOMIC_START()
//    #define U8G_ATOMIC_END()
//  #endif /* __AVR__ */
//#else
  #define U8G_ATOMIC_OR(ptr, val) (*(ptr) |= (val))
  #define U8G_ATOMIC_AND(ptr, val) (*(ptr) &= (val))
  //#define U8G_ATOMIC_START()
  //#define U8G_ATOMIC_END()
//#endif /* U8G_INTERRUPT_SAFE */




