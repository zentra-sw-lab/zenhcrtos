// ostream classes -*- C++ -*-

// Copyright (C) 1997-2017 Free Software Foundation, Inc.
//
// This file is part of the GNU ISO C++ Library.  This library is free
// software; you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the
// Free Software Foundation; either version 3, or (at your option)
// any later version.

// This library is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// Under Section 7 of GPL version 3, you are granted additional
// permissions described in the GCC Runtime Library Exception, version
// 3.1, as published by the Free Software Foundation.

// You should have received a copy of the GNU General Public License and
// a copy of the GCC Runtime Library Exception along with this program;
// see the files COPYING3 and COPYING.RUNTIME respectively.  If not, see
// <http://www.gnu.org/licenses/>.

/** @file bits/ostream.tcc
 *  This is an internal header file, included by other library headers.
 *  Do not attempt to use it directly. @headername{ostream}
 */

//
// ISO C++ 14882: 27.6.2  Output streams
//

#ifndef _OSTREAM_TCC
#define _OSTREAM_TCC 1

#pragma GCC system_header

#include <bits/cxxabi_forced.h>
#ifdef __HCRTOS__
#include <cstdio>
#include <cstring>
#include <streambuf>
#include <type_traits>
#endif

namespace std _GLIBCXX_VISIBILITY(default)
{
_GLIBCXX_BEGIN_NAMESPACE_VERSION

#ifdef __HCRTOS__
  // RTOS-specific helper functions for formatting values
  // These functions avoid template instantiation issues by using SFINAE
  
  namespace
  {
    inline void _rtos_write_unsigned(char* buf, size_t bufsize,
                                     unsigned long long value, unsigned base,
                                     bool uppercase)
    {
      if (bufsize == 0)
        return;
      const char* digits_upper = "0123456789ABCDEF";
      const char* digits_lower = "0123456789abcdef";
      const char* digits = uppercase ? digits_upper : digits_lower;
      char tmp[64];
      size_t idx = 0;
      do
      {
        tmp[idx++] = digits[value % base];
        value /= base;
      } while (value != 0 && idx < sizeof(tmp));
      if (idx == 0)
        tmp[idx++] = '0';
      size_t len = (idx < bufsize - 1) ? idx : bufsize - 1;
      for (size_t i = 0; i < len; ++i)
        buf[i] = tmp[idx - 1 - i];
      buf[len] = '\0';
    }

    inline void _rtos_write_signed_decimal(char* buf, size_t bufsize,
                                           long long value)
    {
      if (bufsize == 0)
        return;
      if (value < 0)
      {
        if (bufsize == 1)
          return;
        buf[0] = '-';
        unsigned long long positive =
            static_cast<unsigned long long>(-(value + 1)) + 1;
        _rtos_write_unsigned(buf + 1, bufsize - 1, positive, 10, false);
      }
      else
      {
        _rtos_write_unsigned(buf, bufsize,
                             static_cast<unsigned long long>(value), 10, false);
      }
    }
  }  // namespace

  // Helper function to format value with format flags
  // Use SFINAE to create separate overloads for different types
  template<typename _ValueT>
  typename std::enable_if<std::is_same<_ValueT, bool>::value, void>::type
  _rtos_format_value_with_flags(char* buf, size_t bufsize, _ValueT __v, std::ios_base::fmtflags __flags) {
    (void)__flags; // Unused for bool
    snprintf(buf, bufsize, "%s", __v ? "true" : "false");
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_pointer<_ValueT>::value, void>::type
  _rtos_format_value_with_flags(char* buf, size_t bufsize, _ValueT __v, std::ios_base::fmtflags __flags) {
    (void)__flags; // Unused for pointers
    const void* ptr = reinterpret_cast<const void*>(__v);
    snprintf(buf, bufsize, "%p", const_cast<void*>(ptr));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_floating_point<_ValueT>::value, void>::type
  _rtos_format_value_with_flags(char* buf, size_t bufsize, _ValueT __v, std::ios_base::fmtflags __flags) {
    (void)__flags; // Unused for floating point
    if (std::is_same<_ValueT, float>::value) {
      snprintf(buf, bufsize, "%f", __v);
    } else if (std::is_same<_ValueT, double>::value) {
      snprintf(buf, bufsize, "%f", __v);
    } else if (std::is_same<_ValueT, long double>::value) {
      snprintf(buf, bufsize, "%Lf", __v);
    } else {
      snprintf(buf, bufsize, "%f", static_cast<double>(__v));
    }
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value &&
                              !std::is_same<_ValueT, bool>::value,
                          void>::type
  _rtos_format_value_with_flags(char* buf, size_t bufsize, _ValueT __v,
                                std::ios_base::fmtflags __flags) {
    const std::ios_base::fmtflags __basefield =
        __flags & std::ios_base::basefield;
    const bool __hex = (__basefield == std::ios_base::hex);
    const bool __oct = (__basefield == std::ios_base::oct);
    const bool __uppercase = (__flags & std::ios_base::uppercase) != 0;

    if (__hex) {
      unsigned long long value =
          static_cast<unsigned long long>(
              static_cast<typename std::make_unsigned<_ValueT>::type>(__v));
      _rtos_write_unsigned(buf, bufsize, value, 16, __uppercase);
      return;
    }
    if (__oct) {
      unsigned long long value =
          static_cast<unsigned long long>(
              static_cast<typename std::make_unsigned<_ValueT>::type>(__v));
      _rtos_write_unsigned(buf, bufsize, value, 8, false);
      return;
    }
    if (std::is_unsigned<_ValueT>::value) {
      unsigned long long value = static_cast<unsigned long long>(__v);
      _rtos_write_unsigned(buf, bufsize, value, 10, false);
    } else {
      long long value = static_cast<long long>(__v);
      _rtos_write_signed_decimal(buf, bufsize, value);
    }
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_pointer<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    const void* ptr = reinterpret_cast<const void*>(__v);
    snprintf(buf, bufsize, "%p", const_cast<void*>(ptr));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_floating_point<_ValueT>::value && std::is_same<_ValueT, float>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%f", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_floating_point<_ValueT>::value && std::is_same<_ValueT, double>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%f", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_floating_point<_ValueT>::value && std::is_same<_ValueT, long double>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%Lf", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && std::is_same<_ValueT, int>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%d", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && std::is_same<_ValueT, long>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%ld", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && std::is_same<_ValueT, long long>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%lld", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && std::is_same<_ValueT, unsigned int>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%u", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && std::is_same<_ValueT, unsigned long>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%lu", __v);
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && std::is_same<_ValueT, unsigned long long>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%llu", __v);
  }
  
  // Generic handlers for types that need conversion
  // Use helper traits to check size comparisons
  template<typename _ValueT>
  struct _rtos_size_le_int : std::integral_constant<bool, (sizeof(_ValueT) <= sizeof(int))> {};
  
  template<typename _ValueT>
  struct _rtos_size_gt_int_le_long : std::integral_constant<bool, (sizeof(_ValueT) > sizeof(int)) && (sizeof(_ValueT) <= sizeof(long))> {};
  
  template<typename _ValueT>
  struct _rtos_size_gt_long : std::integral_constant<bool, (sizeof(_ValueT) > sizeof(long))> {};
  
  template<typename _ValueT>
  struct _rtos_size_le_uint : std::integral_constant<bool, (sizeof(_ValueT) <= sizeof(unsigned int))> {};
  
  template<typename _ValueT>
  struct _rtos_size_gt_uint_le_ulong : std::integral_constant<bool, (sizeof(_ValueT) > sizeof(unsigned int)) && (sizeof(_ValueT) <= sizeof(unsigned long))> {};
  
  template<typename _ValueT>
  struct _rtos_size_gt_ulong : std::integral_constant<bool, (sizeof(_ValueT) > sizeof(unsigned long))> {};
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && 
                          !std::is_same<_ValueT, int>::value && 
                          !std::is_same<_ValueT, long>::value && 
                          !std::is_same<_ValueT, long long>::value &&
                          _rtos_size_le_int<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%d", static_cast<int>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && 
                          !std::is_same<_ValueT, int>::value && 
                          !std::is_same<_ValueT, long>::value && 
                          !std::is_same<_ValueT, long long>::value &&
                          _rtos_size_gt_int_le_long<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%ld", static_cast<long>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_signed<_ValueT>::value && 
                          !std::is_same<_ValueT, int>::value && 
                          !std::is_same<_ValueT, long>::value && 
                          !std::is_same<_ValueT, long long>::value &&
                          _rtos_size_gt_long<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%lld", static_cast<long long>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && 
                          !std::is_same<_ValueT, unsigned int>::value && 
                          !std::is_same<_ValueT, unsigned long>::value && 
                          !std::is_same<_ValueT, unsigned long long>::value &&
                          _rtos_size_le_uint<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%u", static_cast<unsigned int>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && 
                          !std::is_same<_ValueT, unsigned int>::value && 
                          !std::is_same<_ValueT, unsigned long>::value && 
                          !std::is_same<_ValueT, unsigned long long>::value &&
                          _rtos_size_gt_uint_le_ulong<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%lu", static_cast<unsigned long>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_integral<_ValueT>::value && std::is_unsigned<_ValueT>::value && 
                          !std::is_same<_ValueT, unsigned int>::value && 
                          !std::is_same<_ValueT, unsigned long>::value && 
                          !std::is_same<_ValueT, unsigned long long>::value &&
                          _rtos_size_gt_ulong<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%llu", static_cast<unsigned long long>(__v));
  }
  
  template<typename _ValueT>
  typename std::enable_if<std::is_floating_point<_ValueT>::value && 
                          !std::is_same<_ValueT, float>::value && 
                          !std::is_same<_ValueT, double>::value && 
                          !std::is_same<_ValueT, long double>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    snprintf(buf, bufsize, "%f", static_cast<double>(__v));
  }
  
  // Fallback for unknown types
  template<typename _ValueT>
  typename std::enable_if<!std::is_pointer<_ValueT>::value && 
                          !std::is_floating_point<_ValueT>::value && 
                          !std::is_integral<_ValueT>::value, void>::type
  _rtos_format_value(char* buf, size_t bufsize, _ValueT __v) {
    if (sizeof(_ValueT) == sizeof(int)) {
      snprintf(buf, bufsize, "%d", *reinterpret_cast<const int*>(&__v));
    } else if (sizeof(_ValueT) == sizeof(long)) {
      snprintf(buf, bufsize, "%ld", *reinterpret_cast<const long*>(&__v));
    } else if (sizeof(_ValueT) == sizeof(long long)) {
      snprintf(buf, bufsize, "%lld", *reinterpret_cast<const long long*>(&__v));
    } else {
      snprintf(buf, bufsize, "<unknown type>");
    }
  }

  template<typename _CharT, typename _Traits, typename _ValueT>
  typename std::enable_if<std::is_pointer<_ValueT>::value ||
                              std::is_integral<_ValueT>::value ||
                              std::is_floating_point<_ValueT>::value ||
                              std::is_same<_ValueT, bool>::value,
                          void>::type
  _rtos_stream_value(basic_ostream<_CharT, _Traits>& __os, _ValueT __v,
                     ios_base::fmtflags __flags) {
    char buf[64];
    buf[0] = '\0';
    _rtos_format_value_with_flags(buf, sizeof(buf), __v, __flags);
    if (buf[0] == '\0') {
      _rtos_format_value(buf, sizeof(buf), __v);
    }
    buf[sizeof(buf) - 1] = '\0';
    size_t len = strlen(buf);
    basic_streambuf<_CharT, _Traits>* __sb = __os.rdbuf();
    if (__sb != nullptr) {
      if (sizeof(_CharT) == 1) {
        if (len > 0) {
          __sb->sputn(reinterpret_cast<const _CharT*>(buf), len);
        }
      } else {
        _CharT wbuf[64];
        size_t copy_len =
            (len < sizeof(wbuf) / sizeof(wbuf[0]) - 1)
                ? len
                : sizeof(wbuf) / sizeof(wbuf[0]) - 1;
        for (size_t i = 0; i < copy_len; i++) {
          wbuf[i] = static_cast<_CharT>(static_cast<unsigned char>(buf[i]));
        }
        wbuf[copy_len] = _CharT(0);
        __sb->sputn(wbuf, copy_len);
      }
    } else if (sizeof(_CharT) == 1 && len > 0) {
      printf("%s", buf);
    }
  }

  template<typename _CharT, typename _Traits, typename _ValueT>
  typename std::enable_if<
      std::is_same<_ValueT, std::basic_string<_CharT> >::value, void>::type
  _rtos_stream_value(basic_ostream<_CharT, _Traits>& __os, const _ValueT& __str,
                     ios_base::fmtflags) {
    basic_streambuf<_CharT, _Traits>* __sb = __os.rdbuf();
    if (__sb != nullptr) {
      __sb->sputn(__str.data(), __str.size());
    } else if (sizeof(_CharT) == 1) {
      printf("%s", __str.c_str());
    }
  }

  template<typename _CharT, typename _Traits, typename _ValueT>
  typename std::enable_if<
      !std::is_pointer<_ValueT>::value && !std::is_integral<_ValueT>::value &&
          !std::is_floating_point<_ValueT>::value &&
          !std::is_same<_ValueT, bool>::value &&
          !std::is_same<_ValueT, std::basic_string<_CharT> >::value,
      void>::type
  _rtos_stream_value(basic_ostream<_CharT, _Traits>& __os, _ValueT,
                     ios_base::fmtflags) {
    const char* placeholder = "<unsupported>";
    basic_streambuf<_CharT, _Traits>* __sb = __os.rdbuf();
    if (__sb != nullptr) {
      __sb->sputn(reinterpret_cast<const _CharT*>(placeholder),
                  strlen(placeholder));
    } else if (sizeof(_CharT) == 1) {
      printf("%s", placeholder);
    }
  }
#endif // __HCRTOS__

#ifdef __HCRTOS__
  template<typename _CharT, typename _Traits>
  void _rtos_stream_write_cstr(basic_ostream<_CharT, _Traits>& __os,
                               const char* __s, std::size_t __len)
  {
    basic_streambuf<_CharT, _Traits>* __sb = __os.rdbuf();
    if (!__sb)
      {
        if (sizeof(_CharT) == 1 && __len > 0)
          fwrite(__s, 1, __len, stdout);
        return;
      }

    if (sizeof(_CharT) == 1)
      {
        __sb->sputn(reinterpret_cast<const _CharT*>(__s), __len);
        return;
      }

    std::basic_string<_CharT> __tmp;
    __tmp.reserve(__len);
    for (std::size_t i = 0; i < __len; ++i)
      __tmp.push_back(
          static_cast<_CharT>(static_cast<unsigned char>(__s[i])));
    __sb->sputn(__tmp.data(), __tmp.size());
  }
#endif

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    operator<<(basic_ostream<_CharT, _Traits>& __out, const char* __s)
    {
      typedef basic_ostream<_CharT, _Traits> __ostream_type;
      typename __ostream_type::sentry __cerb(__out);
      if (__cerb && __s)
        {
#ifdef __HCRTOS__
          _rtos_stream_write_cstr(__out, __s, std::strlen(__s));
#else
          __out._M_insert(__s);
#endif
        }
      return __out;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>::sentry::
    sentry(basic_ostream<_CharT, _Traits>& __os)
    : _M_ok(false), _M_os(__os)
    {
      // XXX MT
      if (__os.tie() && __os.good())
	__os.tie()->flush();

      if (__os.good())
	_M_ok = true;
      else
	__os.setstate(ios_base::failbit);
    }

  template<typename _CharT, typename _Traits>
    template<typename _ValueT>
      basic_ostream<_CharT, _Traits>&
      basic_ostream<_CharT, _Traits>::
      _M_insert(_ValueT __v)
      {
	sentry __cerb(*this);
	if (__cerb)
	  {
	    ios_base::iostate __err = ios_base::goodbit;
	    __try
	      {
#ifdef __HCRTOS__
		_rtos_stream_value(*this, __v, this->flags());
#else
		const __num_put_type& __np = __check_facet(this->_M_num_put);
		if (__np.put(*this, *this, this->fill(), __v).failed())
		  __err |= ios_base::badbit;
#endif
	      }
	    __catch(__cxxabiv1::__forced_unwind&)
	      {
		this->_M_setstate(ios_base::badbit);		
		__throw_exception_again;
	      }
	    __catch(...)
	      { this->_M_setstate(ios_base::badbit); }
	    if (__err)
	      this->setstate(__err);
	  }
	return *this;
      }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    operator<<(short __n)
    {
      // _GLIBCXX_RESOLVE_LIB_DEFECTS
      // 117. basic_ostream uses nonexistent num_put member functions.
      // Use _M_insert template method which handles RTOS correctly
      return _M_insert(__n);
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    operator<<(int __n)
    {
      // _GLIBCXX_RESOLVE_LIB_DEFECTS
      // 117. basic_ostream uses nonexistent num_put member functions.
      // Use _M_insert template method which handles RTOS correctly
      return _M_insert(__n);
    }
  
  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    operator<<(__streambuf_type* __sbin)
    {
      ios_base::iostate __err = ios_base::goodbit;
      sentry __cerb(*this);
      if (__cerb && __sbin)
	{
	  __try
	    {
	      if (!__copy_streambufs(__sbin, this->rdbuf()))
		__err |= ios_base::failbit;
	    }
	  __catch(__cxxabiv1::__forced_unwind&)
	    {
	      this->_M_setstate(ios_base::badbit);		
	      __throw_exception_again;
	    }
	  __catch(...)
	    { this->_M_setstate(ios_base::failbit); }
	}
      else if (!__sbin)
	__err |= ios_base::badbit;
      if (__err)
	this->setstate(__err);
      return *this;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    put(char_type __c)
    {
      // _GLIBCXX_RESOLVE_LIB_DEFECTS
      // DR 60. What is a formatted input function?
      // basic_ostream::put(char_type) is an unformatted output function.
      // DR 63. Exception-handling policy for unformatted output.
      // Unformatted output functions should catch exceptions thrown
      // from streambuf members.
      sentry __cerb(*this);
      if (__cerb)
	{
	  ios_base::iostate __err = ios_base::goodbit;
#ifdef __HCRTOS__
	  // RTOS-specific: safely handle rdbuf()->sputc()
	  basic_streambuf<_CharT, _Traits>* __sb = this->rdbuf();
	  if (__sb != nullptr)
	    {
	      __try
		{
		  const int_type __put = __sb->sputc(__c);
		  if (traits_type::eq_int_type(__put, traits_type::eof()))
		    __err |= ios_base::badbit;
		}
	      __catch(__cxxabiv1::__forced_unwind&)
		{
		  this->_M_setstate(ios_base::badbit);		
		  __throw_exception_again;
		}
	      __catch(...)
		{ this->_M_setstate(ios_base::badbit); }
	    }
	  else
	    {
	      // Fallback: use putchar for standard streams
	      putchar(__c);
	    }
#else
	  __try
	    {
	      const int_type __put = this->rdbuf()->sputc(__c);
	      if (traits_type::eq_int_type(__put, traits_type::eof()))
		__err |= ios_base::badbit;
	    }
	  __catch(__cxxabiv1::__forced_unwind&)
	    {
	      this->_M_setstate(ios_base::badbit);		
	      __throw_exception_again;
	    }
	  __catch(...)
	    { this->_M_setstate(ios_base::badbit); }
#endif
	  if (__err)
	    this->setstate(__err);
	}
      return *this;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    write(const _CharT* __s, streamsize __n)
    {
      // _GLIBCXX_RESOLVE_LIB_DEFECTS
      // DR 60. What is a formatted input function?
      // basic_ostream::write(const char_type*, streamsize) is an
      // unformatted output function.
      // DR 63. Exception-handling policy for unformatted output.
      // Unformatted output functions should catch exceptions thrown
      // from streambuf members.
      sentry __cerb(*this);
      if (__cerb)
	{
	  __try
	    { _M_write(__s, __n); }
	  __catch(__cxxabiv1::__forced_unwind&)
	    {
	      this->_M_setstate(ios_base::badbit);		
	      __throw_exception_again;
	    }
	  __catch(...)
	    { this->_M_setstate(ios_base::badbit); }
	}
      return *this;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    flush()
    {
      // _GLIBCXX_RESOLVE_LIB_DEFECTS
      // DR 60. What is a formatted input function?
      // basic_ostream::flush() is *not* an unformatted output function.
      ios_base::iostate __err = ios_base::goodbit;
      __try
	{
	  if (this->rdbuf() && this->rdbuf()->pubsync() == -1)
	    __err |= ios_base::badbit;
	}
      __catch(__cxxabiv1::__forced_unwind&)
	{
	  this->_M_setstate(ios_base::badbit);		
	  __throw_exception_again;
	}
      __catch(...)
	{ this->_M_setstate(ios_base::badbit); }
      if (__err)
	this->setstate(__err);
      return *this;
    }

  template<typename _CharT, typename _Traits>
    typename basic_ostream<_CharT, _Traits>::pos_type
    basic_ostream<_CharT, _Traits>::
    tellp()
    {
      pos_type __ret = pos_type(-1);
      __try
	{
	  if (!this->fail())
	    __ret = this->rdbuf()->pubseekoff(0, ios_base::cur, ios_base::out);
	}
      __catch(__cxxabiv1::__forced_unwind&)
	{
	  this->_M_setstate(ios_base::badbit);		
	  __throw_exception_again;
	}
      __catch(...)
	{ this->_M_setstate(ios_base::badbit); }
      return __ret;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    seekp(pos_type __pos)
    {
      ios_base::iostate __err = ios_base::goodbit;
      __try
	{
	  if (!this->fail())
	    {
	      // _GLIBCXX_RESOLVE_LIB_DEFECTS
	      // 136.  seekp, seekg setting wrong streams?
	      const pos_type __p = this->rdbuf()->pubseekpos(__pos,
							     ios_base::out);

	      // 129. Need error indication from seekp() and seekg()
	      if (__p == pos_type(off_type(-1)))
		__err |= ios_base::failbit;
	    }
	}
      __catch(__cxxabiv1::__forced_unwind&)
	{
	  this->_M_setstate(ios_base::badbit);		
	  __throw_exception_again;
	}
      __catch(...)
	{ this->_M_setstate(ios_base::badbit); }
      if (__err)
	this->setstate(__err);
      return *this;
    }

  template<typename _CharT, typename _Traits>
    basic_ostream<_CharT, _Traits>&
    basic_ostream<_CharT, _Traits>::
    seekp(off_type __off, ios_base::seekdir __dir)
    {
      ios_base::iostate __err = ios_base::goodbit;
      __try
	{
	  if (!this->fail())
	    {
	      // _GLIBCXX_RESOLVE_LIB_DEFECTS
	      // 136.  seekp, seekg setting wrong streams?
	      const pos_type __p = this->rdbuf()->pubseekoff(__off, __dir,
							     ios_base::out);

	      // 129. Need error indication from seekp() and seekg()
	      if (__p == pos_type(off_type(-1)))
		__err |= ios_base::failbit;
	    }
	}
      __catch(__cxxabiv1::__forced_unwind&)
	{
	  this->_M_setstate(ios_base::badbit);		
	  __throw_exception_again;
	}
      __catch(...)
	{ this->_M_setstate(ios_base::badbit); }
      if (__err)
	this->setstate(__err);
      return *this;
    }

  // Inhibit implicit instantiations for required instantiations,
  // which are defined via explicit instantiations elsewhere.
#if _GLIBCXX_EXTERN_TEMPLATE
  extern template class basic_ostream<char>;
  extern template ostream& endl(ostream&);
  extern template ostream& ends(ostream&);
  extern template ostream& flush(ostream&);
  extern template ostream& operator<<(ostream&, char);
  extern template ostream& operator<<(ostream&, unsigned char);
  extern template ostream& operator<<(ostream&, signed char);
  extern template ostream& operator<<(ostream&, const char*);
  extern template ostream& operator<<(ostream&, const unsigned char*);
  extern template ostream& operator<<(ostream&, const signed char*);

  extern template ostream& ostream::_M_insert(long);
  extern template ostream& ostream::_M_insert(unsigned long);
  extern template ostream& ostream::_M_insert(bool);
#ifdef _GLIBCXX_USE_LONG_LONG
  extern template ostream& ostream::_M_insert(long long);
  extern template ostream& ostream::_M_insert(unsigned long long);
#endif
  extern template ostream& ostream::_M_insert(double);
  extern template ostream& ostream::_M_insert(long double);
  extern template ostream& ostream::_M_insert(const void*);

#ifdef _GLIBCXX_USE_WCHAR_T
  extern template class basic_ostream<wchar_t>;
  extern template wostream& endl(wostream&);
  extern template wostream& ends(wostream&);
  extern template wostream& flush(wostream&);
  extern template wostream& operator<<(wostream&, wchar_t);
  extern template wostream& operator<<(wostream&, char);
  extern template wostream& operator<<(wostream&, const wchar_t*);
  extern template wostream& operator<<(wostream&, const char*);

  extern template wostream& wostream::_M_insert(long);
  extern template wostream& wostream::_M_insert(unsigned long);
  extern template wostream& wostream::_M_insert(bool);
#ifdef _GLIBCXX_USE_LONG_LONG
  extern template wostream& wostream::_M_insert(long long);
  extern template wostream& wostream::_M_insert(unsigned long long);
#endif
  extern template wostream& wostream::_M_insert(double);
  extern template wostream& wostream::_M_insert(long double);
  extern template wostream& wostream::_M_insert(const void*);
#endif
#endif

_GLIBCXX_END_NAMESPACE_VERSION
} // namespace std

#endif
