/* The PowerPC build's locale facet ids (std::locale::id: one size_t, the facet's index in a locale).

   libstdc++ defines these as weak data in the zero-filled sections of locale-inst.o and wlocale-inst.o (and their
   cxx11- twins); num_get<char>::id is the last word of locale-inst.o's. On Mac OS 9 it held an address, not an
   index, and the first std::ifstream stopped with an error of type 2. With these strong definitions every reference
   uses a word of this file's data, and the ids read 0, 1, 4, 3 (ctype, codecvt, num_put, num_get). Built with
   -fno-zero-initialized-in-bss (CMakeLists.txt). The 68000 build links ELF and does not need them. */

unsigned long _ZNSt10moneypunctIcLb0EE2idE = 0;
unsigned long _ZNSt10moneypunctIcLb1EE2idE = 0;
unsigned long _ZNSt10moneypunctIwLb0EE2idE = 0;
unsigned long _ZNSt10moneypunctIwLb1EE2idE = 0;
unsigned long _ZNSt11__timepunctIcE2idE = 0;
unsigned long _ZNSt11__timepunctIwE2idE = 0;
unsigned long _ZNSt7__cxx1110moneypunctIcLb0EE2idE = 0;
unsigned long _ZNSt7__cxx1110moneypunctIcLb1EE2idE = 0;
unsigned long _ZNSt7__cxx1110moneypunctIwLb0EE2idE = 0;
unsigned long _ZNSt7__cxx1110moneypunctIwLb1EE2idE = 0;
unsigned long _ZNSt7__cxx117collateIcE2idE = 0;
unsigned long _ZNSt7__cxx117collateIwE2idE = 0;
unsigned long _ZNSt7__cxx118messagesIcE2idE = 0;
unsigned long _ZNSt7__cxx118messagesIwE2idE = 0;
unsigned long _ZNSt7__cxx118numpunctIcE2idE = 0;
unsigned long _ZNSt7__cxx118numpunctIwE2idE = 0;
unsigned long _ZNSt7__cxx118time_getIcSt19istreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt7__cxx118time_getIwSt19istreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt7__cxx119money_getIcSt19istreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt7__cxx119money_getIwSt19istreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt7__cxx119money_putIcSt19ostreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt7__cxx119money_putIwSt19ostreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt7collateIcE2idE = 0;
unsigned long _ZNSt7collateIwE2idE = 0;
unsigned long _ZNSt7num_getIcSt19istreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt7num_getIwSt19istreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt7num_putIcSt19ostreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt7num_putIwSt19ostreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt8messagesIcE2idE = 0;
unsigned long _ZNSt8messagesIwE2idE = 0;
unsigned long _ZNSt8numpunctIcE2idE = 0;
unsigned long _ZNSt8numpunctIwE2idE = 0;
unsigned long _ZNSt8time_getIcSt19istreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt8time_getIwSt19istreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt8time_putIcSt19ostreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt8time_putIwSt19ostreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt9money_getIcSt19istreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt9money_getIwSt19istreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
unsigned long _ZNSt9money_putIcSt19ostreambuf_iteratorIcSt11char_traitsIcEEE2idE = 0;
unsigned long _ZNSt9money_putIwSt19ostreambuf_iteratorIwSt11char_traitsIwEEE2idE = 0;
