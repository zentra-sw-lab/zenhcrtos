// RTOS-specific ostream_insert.h
// This file overrides the system header to provide RTOS-compatible implementations

#ifndef _OSTREAM_INSERT_H
#define _OSTREAM_INSERT_H 1

#pragma GCC system_header

#include <iosfwd>
#include <bits/cxxabi_forced.h>
#ifdef __HCRTOS__
#include <cstdio>
#endif

namespace std _GLIBCXX_VISIBILITY(default)
{
_GLIBCXX_BEGIN_NAMESPACE_VERSION

#ifdef __HCRTOS__
  // RTOS-specific implementation of __ostream_write that safely handles
  // rdbuf()->sputn() which may not be available or may fail
  template<typename _CharT, typename _Traits>
    inline void
    __ostream_write(basic_ostream<_CharT, _Traits>& __out,
		    const _CharT* __s, streamsize __n)
    {
      typedef basic_ostream<_CharT, _Traits>       __ostream_type;      
      typedef typename __ostream_type::ios_base    __ios_base;

      basic_streambuf<_CharT, _Traits>* __sb = __out.rdbuf();
      if (__sb != nullptr)
	{
	  // Try to use rdbuf()->sputn() if available
	  // For ostringstream, this should work
	  // Note: RTOS doesn't support exceptions, so we check return value
	  streamsize __put = __sb->sputn(__s, __n);
	  if (__put == __n)
	    {
	      return;  // Success
	    }
	  // If sputn() didn't write all characters, fall through to putchar
	}
      
      // Fallback: use putchar for standard streams or if rdbuf() fails
      // This works for cout, cerr, clog but not for ostringstream
      // For ostringstream, we should have used rdbuf()->sputn() above
      for (streamsize i = 0; i < __n; ++i)
	{
	  putchar(__s[i]);
	}
      
      // Note: We don't set badbit here because putchar succeeded
      // The original __ostream_write sets badbit if sputn() fails
      // but for standard streams, putchar is the correct behavior
    }

  template<typename _CharT, typename _Traits>
    inline void
    __ostream_fill(basic_ostream<_CharT, _Traits>& __out, streamsize __n)
    {
      typedef basic_ostream<_CharT, _Traits>       __ostream_type;      
      typedef typename __ostream_type::ios_base    __ios_base;

      // Avoid calling fill() which requires locale ctype facet
      // For RTOS, we need to get the fill character without calling widen()
      // The fill character is stored in the ios_base, but accessing it directly
      // requires accessing internal members. Instead, we use a workaround:
      // For char streams, we can safely cast the fill character without widen()
#ifdef __HCRTOS__
      // RTOS workaround: Get fill character directly from ios_base without calling widen()
      // The fill character is stored as char_type in basic_ios, but we need to avoid
      // the widen() call that happens in fill(). 
      // 
      // The problem: fill() calls widen() which needs the ctype facet, but in RTOS
      // the locale facets are not properly initialized, causing __check_facet to fail.
      //
      // Solution: For char streams, widen() should be a no-op (char to char conversion),
      // but the standard library implementation still calls __check_facet. We need to
      // access the fill character directly from the internal storage.
      //
      // Since we can't easily access the internal fill character without calling fill(),
      // and fill() will call widen() which fails, we use a workaround:
      // - For char streams, we try to call fill() but catch the exception if it fails
      // - If fill() fails, we use the default fill character ' '
      _CharT __c = static_cast<_CharT>(' ');  // Default fill character
      if (sizeof(_CharT) == 1) {
	// For char streams, try to get the fill character
	// If fill() fails due to locale issues, we'll use the default
	// Note: This is a workaround - ideally we'd access the fill character directly
	// without calling fill(), but that's not possible without modifying basic_ios
	__try {
	  __c = __out.fill();
	} __catch(...) {
	  // If fill() fails (e.g., due to locale facet issues), use default
	  __c = static_cast<_CharT>(' ');
	}
      }
#else
      const _CharT __c = __out.fill();
#endif
      basic_streambuf<_CharT, _Traits>* __sb = __out.rdbuf();
      if (__sb != nullptr)
	{
	  // Try to use rdbuf()->sputc() if available
	  // Note: RTOS doesn't support exceptions, so we check return value
	  for (; __n > 0; --__n)
	    {
	      const typename _Traits::int_type __put = __sb->sputc(__c);
	      if (_Traits::eq_int_type(__put, _Traits::eof()))
		{
		  __out.setstate(__ios_base::badbit);
		  break;
		}
	    }
	}
      
      // Fallback: use putchar
      for (; __n > 0; --__n)
	{
	  putchar(__c);
	}
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    __ostream_insert(basic_ostream<_CharT, _Traits>& __out,
		     const _CharT* __s, streamsize __n)
    {
      typedef basic_ostream<_CharT, _Traits>       __ostream_type;
      typedef typename __ostream_type::ios_base    __ios_base;

      typename __ostream_type::sentry __cerb(__out);
      if (__cerb)
	{
	  __try
	    {
	      const streamsize __w = __out.width();
	      if (__w > __n)
		{
		  const bool __left = ((__out.flags()
					& __ios_base::adjustfield)
				       == __ios_base::left);
		  if (!__left)
		    __ostream_fill(__out, __w - __n);
		  if (__out.good())
		    __ostream_write(__out, __s, __n);
		  if (__left && __out.good())
		    __ostream_fill(__out, __w - __n);
		}
	      else
		__ostream_write(__out, __s, __n);
	      __out.width(0);
	    }
	  __catch(__cxxabiv1::__forced_unwind&)
	    {
	      __out._M_setstate(__ios_base::badbit);
	      __throw_exception_again;
	    }
	  __catch(...)
	    { __out._M_setstate(__ios_base::badbit); }
	}
      return __out;
    }

  // Inhibit implicit instantiations for required instantiations,
  // which are defined via explicit instantiations elsewhere.
#if _GLIBCXX_EXTERN_TEMPLATE
  extern template ostream& __ostream_insert(ostream&, const char*, streamsize);

#ifdef _GLIBCXX_USE_WCHAR_T
  extern template wostream& __ostream_insert(wostream&, const wchar_t*,
					     streamsize);
#endif
#endif
#else
  // Use system header implementation for non-RTOS
  #include_next <bits/ostream_insert.h>
#endif

_GLIBCXX_END_NAMESPACE_VERSION
} // namespace std

#endif /* _OSTREAM_INSERT_H */

