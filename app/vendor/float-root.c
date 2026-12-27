/* GCC can fold a narrowing double square root into a sqrtf import.
   The isolated ABI provides double sqrt. Keep the narrowing local. */
#ifdef __sh__
extern double cfw_math_sqrt(double) __asm__("sqrt");
float sqrtf(float v){return (float)cfw_math_sqrt((double)v);}
#endif
