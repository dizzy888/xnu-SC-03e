/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison implementation for Yacc-like parsers in C

   Copyright (C) 1984, 1989-1990, 2000-2015, 2018-2021 Free Software Foundation,
   Inc.

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <https://www.gnu.org/licenses/>.  */

/* As a special exception, you may create a larger work that contains
   part or all of the Bison parser skeleton and distribute that work
   under terms of your choice, so long as that work isn't itself a
   parser generator using the skeleton or a modified version thereof
   as a parser skeleton.  Alternatively, if you modify or redistribute
   the parser skeleton itself, you may (at your option) remove this
   special exception, which will cause the skeleton and the resulting
   Bison output files to be licensed under the GNU General Public
   License without this special exception.

   This special exception was added by the Free Software Foundation in
   version 2.2 of Bison.  */

/* C LALR(1) parser skeleton written by Richard Stallman, by
   simplifying the original so-called "semantic" parser.  */

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output, and Bison version.  */
#define YYBISON 30802

/* Bison version string.  */
#define YYBISON_VERSION "3.8.2"

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 0

/* Push parsers.  */
#define YYPUSH 0

/* Pull parsers.  */
#define YYPULL 1





# ifndef YY_CAST
#  ifdef __cplusplus
#   define YY_CAST(Type, Val) static_cast<Type> (Val)
#   define YY_REINTERPRET_CAST(Type, Val) reinterpret_cast<Type> (Val)
#  else
#   define YY_CAST(Type, Val) ((Type) (Val))
#   define YY_REINTERPRET_CAST(Type, Val) ((Type) (Val))
#  endif
# endif
# ifndef YY_NULLPTR
#  if defined __cplusplus
#   if 201103L <= __cplusplus
#    define YY_NULLPTR nullptr
#   else
#    define YY_NULLPTR 0
#   endif
#  else
#   define YY_NULLPTR ((void*)0)
#  endif
# endif

#include "parser.h"
/* Symbol kind.  */
enum yysymbol_kind_t
{
  YYSYMBOL_YYEMPTY = -2,
  YYSYMBOL_YYEOF = 0,                      /* "end of file"  */
  YYSYMBOL_YYerror = 1,                    /* error  */
  YYSYMBOL_YYUNDEF = 2,                    /* "invalid token"  */
  YYSYMBOL_ADDRMOD = 3,                    /* ADDRMOD  */
  YYSYMBOL_AND = 4,                        /* AND  */
  YYSYMBOL_ANY = 5,                        /* ANY  */
  YYSYMBOL_ARGS = 6,                       /* ARGS  */
  YYSYMBOL_AT = 7,                         /* AT  */
  YYSYMBOL_BIN = 8,                        /* BIN  */
  YYSYMBOL_BUILDDIR = 9,                   /* BUILDDIR  */
  YYSYMBOL_COMMA = 10,                     /* COMMA  */
  YYSYMBOL_CONFIG = 11,                    /* CONFIG  */
  YYSYMBOL_CONFIGDIR = 12,                 /* CONFIGDIR  */
  YYSYMBOL_CONTROLLER = 13,                /* CONTROLLER  */
  YYSYMBOL_CPU = 14,                       /* CPU  */
  YYSYMBOL_CSR = 15,                       /* CSR  */
  YYSYMBOL_DEVICE = 16,                    /* DEVICE  */
  YYSYMBOL_DISK = 17,                      /* DISK  */
  YYSYMBOL_DRIVE = 18,                     /* DRIVE  */
  YYSYMBOL_DST = 19,                       /* DST  */
  YYSYMBOL_DUMPS = 20,                     /* DUMPS  */
  YYSYMBOL_EQUALS = 21,                    /* EQUALS  */
  YYSYMBOL_FLAGS = 22,                     /* FLAGS  */
  YYSYMBOL_IDENT = 23,                     /* IDENT  */
  YYSYMBOL_INIT = 24,                      /* INIT  */
  YYSYMBOL_MACHINE = 25,                   /* MACHINE  */
  YYSYMBOL_MAJOR = 26,                     /* MAJOR  */
  YYSYMBOL_MASTER = 27,                    /* MASTER  */
  YYSYMBOL_MAXUSERS = 28,                  /* MAXUSERS  */
  YYSYMBOL_MAXDSIZ = 29,                   /* MAXDSIZ  */
  YYSYMBOL_MBA = 30,                       /* MBA  */
  YYSYMBOL_MBII = 31,                      /* MBII  */
  YYSYMBOL_MINOR = 32,                     /* MINOR  */
  YYSYMBOL_MINUS = 33,                     /* MINUS  */
  YYSYMBOL_NEXUS = 34,                     /* NEXUS  */
  YYSYMBOL_OBJECTDIR = 35,                 /* OBJECTDIR  */
  YYSYMBOL_ON = 36,                        /* ON  */
  YYSYMBOL_OPTIONS = 37,                   /* OPTIONS  */
  YYSYMBOL_MAKEOPTIONS = 38,               /* MAKEOPTIONS  */
  YYSYMBOL_PRIORITY = 39,                  /* PRIORITY  */
  YYSYMBOL_PROFILE = 40,                   /* PROFILE  */
  YYSYMBOL_PSEUDO_DEVICE = 41,             /* PSEUDO_DEVICE  */
  YYSYMBOL_ROOT = 42,                      /* ROOT  */
  YYSYMBOL_SEMICOLON = 43,                 /* SEMICOLON  */
  YYSYMBOL_SIZE = 44,                      /* SIZE  */
  YYSYMBOL_SLAVE = 45,                     /* SLAVE  */
  YYSYMBOL_SOURCEDIR = 46,                 /* SOURCEDIR  */
  YYSYMBOL_SWAP = 47,                      /* SWAP  */
  YYSYMBOL_TIMEZONE = 48,                  /* TIMEZONE  */
  YYSYMBOL_TRACE = 49,                     /* TRACE  */
  YYSYMBOL_UBA = 50,                       /* UBA  */
  YYSYMBOL_VECTOR = 51,                    /* VECTOR  */
  YYSYMBOL_VME = 52,                       /* VME  */
  YYSYMBOL_VME16D16 = 53,                  /* VME16D16  */
  YYSYMBOL_VME24D16 = 54,                  /* VME24D16  */
  YYSYMBOL_VME32D16 = 55,                  /* VME32D16  */
  YYSYMBOL_VME16D32 = 56,                  /* VME16D32  */
  YYSYMBOL_VME24D32 = 57,                  /* VME24D32  */
  YYSYMBOL_VME32D32 = 58,                  /* VME32D32  */
  YYSYMBOL_LUN = 59,                       /* LUN  */
  YYSYMBOL_SLOT = 60,                      /* SLOT  */
  YYSYMBOL_TAPE = 61,                      /* TAPE  */
  YYSYMBOL_ID = 62,                        /* ID  */
  YYSYMBOL_NUMBER = 63,                    /* NUMBER  */
  YYSYMBOL_FPNUMBER = 64,                  /* FPNUMBER  */
  YYSYMBOL_YYACCEPT = 65,                  /* $accept  */
  YYSYMBOL_Configuration = 66,             /* Configuration  */
  YYSYMBOL_Many_specs = 67,                /* Many_specs  */
  YYSYMBOL_Spec = 68,                      /* Spec  */
  YYSYMBOL_Config_spec = 69,               /* Config_spec  */
  YYSYMBOL_System_spec = 70,               /* System_spec  */
  YYSYMBOL_System_id = 71,                 /* System_id  */
  YYSYMBOL_System_parameter_list = 72,     /* System_parameter_list  */
  YYSYMBOL_System_parameter = 73,          /* System_parameter  */
  YYSYMBOL_swap_spec = 74,                 /* swap_spec  */
  YYSYMBOL_swap_device_list = 75,          /* swap_device_list  */
  YYSYMBOL_swap_device = 76,               /* swap_device  */
  YYSYMBOL_swap_device_spec = 77,          /* swap_device_spec  */
  YYSYMBOL_root_spec = 78,                 /* root_spec  */
  YYSYMBOL_root_device_spec = 79,          /* root_device_spec  */
  YYSYMBOL_dump_spec = 80,                 /* dump_spec  */
  YYSYMBOL_dump_device_spec = 81,          /* dump_device_spec  */
  YYSYMBOL_arg_spec = 82,                  /* arg_spec  */
  YYSYMBOL_arg_device_spec = 83,           /* arg_device_spec  */
  YYSYMBOL_major_minor = 84,               /* major_minor  */
  YYSYMBOL_optional_on = 85,               /* optional_on  */
  YYSYMBOL_optional_size = 86,             /* optional_size  */
  YYSYMBOL_device_name = 87,               /* device_name  */
  YYSYMBOL_Opt_list = 88,                  /* Opt_list  */
  YYSYMBOL_Option = 89,                    /* Option  */
  YYSYMBOL_Opt_value = 90,                 /* Opt_value  */
  YYSYMBOL_Save_id = 91,                   /* Save_id  */
  YYSYMBOL_Mkopt_list = 92,                /* Mkopt_list  */
  YYSYMBOL_Mkoption = 93,                  /* Mkoption  */
  YYSYMBOL_Dev = 94,                       /* Dev  */
  YYSYMBOL_Device_spec = 95,               /* Device_spec  */
  YYSYMBOL_Dev_name = 96,                  /* Dev_name  */
  YYSYMBOL_Init_dev = 97,                  /* Init_dev  */
  YYSYMBOL_Dev_info = 98,                  /* Dev_info  */
  YYSYMBOL_Con_info = 99,                  /* Con_info  */
  YYSYMBOL_Info_list = 100,                /* Info_list  */
  YYSYMBOL_Info = 101,                     /* Info  */
  YYSYMBOL_Value = 102,                    /* Value  */
  YYSYMBOL_Int_spec = 103,                 /* Int_spec  */
  YYSYMBOL_Vec_spec = 104,                 /* Vec_spec  */
  YYSYMBOL_Id_list = 105                   /* Id_list  */
};
typedef enum yysymbol_kind_t yysymbol_kind_t;


/* Second part of user prologue.  */
#line 116 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"


#include "config.h"
#include <ctype.h>
#include <stdio.h>

struct	device cur;
struct	device *curp = 0;
char	*temp_id;
char	*val_id;
/* char	*malloc(); */

int yylex(void);

int finddev(dev_t dev);
int alreadychecked(dev_t dev, dev_t list[], dev_t *last);
void deverror(const char *systemname, const char *devtype);
void mkconf(char *sysname);
struct file_list *newswap(void);
void mkswap(struct file_list *syslist, struct file_list *fl, int size);
struct device *huhcon(const char *dev);
void check_nexus(struct device *dev, int num);
void check_slot(struct device *dev, int num);
void checksystemspec(struct file_list *fl);
void verifysystemspecs(void);
dev_t *verifyswap(struct file_list *fl, dev_t checked[], dev_t *pchecked);
struct device *dconnect(const char *dev, int num);


#line 238 "parser.c"


#ifdef short
# undef short
#endif

/* On compilers that do not define __PTRDIFF_MAX__ etc., make sure
   <limits.h> and (if available) <stdint.h> are included
   so that the code can choose integer types of a good width.  */

#ifndef __PTRDIFF_MAX__
# include <limits.h> /* INFRINGES ON USER NAME SPACE */
# if defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stdint.h> /* INFRINGES ON USER NAME SPACE */
#  define YY_STDINT_H
# endif
#endif

/* Narrow types that promote to a signed type and that can represent a
   signed or unsigned integer of at least N bits.  In tables they can
   save space and decrease cache pressure.  Promoting to a signed type
   helps avoid bugs in integer arithmetic.  */

#ifdef __INT_LEAST8_MAX__
typedef __INT_LEAST8_TYPE__ yytype_int8;
#elif defined YY_STDINT_H
typedef int_least8_t yytype_int8;
#else
typedef signed char yytype_int8;
#endif

#ifdef __INT_LEAST16_MAX__
typedef __INT_LEAST16_TYPE__ yytype_int16;
#elif defined YY_STDINT_H
typedef int_least16_t yytype_int16;
#else
typedef short yytype_int16;
#endif

/* Work around bug in HP-UX 11.23, which defines these macros
   incorrectly for preprocessor constants.  This workaround can likely
   be removed in 2023, as HPE has promised support for HP-UX 11.23
   (aka HP-UX 11i v2) only through the end of 2022; see Table 2 of
   <https://h20195.www2.hpe.com/V2/getpdf.aspx/4AA4-7673ENW.pdf>.  */
#ifdef __hpux
# undef UINT_LEAST8_MAX
# undef UINT_LEAST16_MAX
# define UINT_LEAST8_MAX 255
# define UINT_LEAST16_MAX 65535
#endif

#if defined __UINT_LEAST8_MAX__ && __UINT_LEAST8_MAX__ <= __INT_MAX__
typedef __UINT_LEAST8_TYPE__ yytype_uint8;
#elif (!defined __UINT_LEAST8_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST8_MAX <= INT_MAX)
typedef uint_least8_t yytype_uint8;
#elif !defined __UINT_LEAST8_MAX__ && UCHAR_MAX <= INT_MAX
typedef unsigned char yytype_uint8;
#else
typedef short yytype_uint8;
#endif

#if defined __UINT_LEAST16_MAX__ && __UINT_LEAST16_MAX__ <= __INT_MAX__
typedef __UINT_LEAST16_TYPE__ yytype_uint16;
#elif (!defined __UINT_LEAST16_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST16_MAX <= INT_MAX)
typedef uint_least16_t yytype_uint16;
#elif !defined __UINT_LEAST16_MAX__ && USHRT_MAX <= INT_MAX
typedef unsigned short yytype_uint16;
#else
typedef int yytype_uint16;
#endif

#ifndef YYPTRDIFF_T
# if defined __PTRDIFF_TYPE__ && defined __PTRDIFF_MAX__
#  define YYPTRDIFF_T __PTRDIFF_TYPE__
#  define YYPTRDIFF_MAXIMUM __PTRDIFF_MAX__
# elif defined PTRDIFF_MAX
#  ifndef ptrdiff_t
#   include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  endif
#  define YYPTRDIFF_T ptrdiff_t
#  define YYPTRDIFF_MAXIMUM PTRDIFF_MAX
# else
#  define YYPTRDIFF_T long
#  define YYPTRDIFF_MAXIMUM LONG_MAX
# endif
#endif

#ifndef YYSIZE_T
# ifdef __SIZE_TYPE__
#  define YYSIZE_T __SIZE_TYPE__
# elif defined size_t
#  define YYSIZE_T size_t
# elif defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# else
#  define YYSIZE_T unsigned
# endif
#endif

#define YYSIZE_MAXIMUM                                  \
  YY_CAST (YYPTRDIFF_T,                                 \
           (YYPTRDIFF_MAXIMUM < YY_CAST (YYSIZE_T, -1)  \
            ? YYPTRDIFF_MAXIMUM                         \
            : YY_CAST (YYSIZE_T, -1)))

#define YYSIZEOF(X) YY_CAST (YYPTRDIFF_T, sizeof (X))


/* Stored state numbers (used for stacks). */
typedef yytype_uint8 yy_state_t;

/* State numbers in computations.  */
typedef int yy_state_fast_t;

#ifndef YY_
# if defined YYENABLE_NLS && YYENABLE_NLS
#  if ENABLE_NLS
#   include <libintl.h> /* INFRINGES ON USER NAME SPACE */
#   define YY_(Msgid) dgettext ("bison-runtime", Msgid)
#  endif
# endif
# ifndef YY_
#  define YY_(Msgid) Msgid
# endif
#endif


#ifndef YY_ATTRIBUTE_PURE
# if defined __GNUC__ && 2 < __GNUC__ + (96 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_PURE __attribute__ ((__pure__))
# else
#  define YY_ATTRIBUTE_PURE
# endif
#endif

#ifndef YY_ATTRIBUTE_UNUSED
# if defined __GNUC__ && 2 < __GNUC__ + (7 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_UNUSED __attribute__ ((__unused__))
# else
#  define YY_ATTRIBUTE_UNUSED
# endif
#endif

/* Suppress unused-variable warnings by "using" E.  */
#if ! defined lint || defined __GNUC__
# define YY_USE(E) ((void) (E))
#else
# define YY_USE(E) /* empty */
#endif

/* Suppress an incorrect diagnostic about yylval being uninitialized.  */
#if defined __GNUC__ && ! defined __ICC && 406 <= __GNUC__ * 100 + __GNUC_MINOR__
# if __GNUC__ * 100 + __GNUC_MINOR__ < 407
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")
# else
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")              \
    _Pragma ("GCC diagnostic ignored \"-Wmaybe-uninitialized\"")
# endif
# define YY_IGNORE_MAYBE_UNINITIALIZED_END      \
    _Pragma ("GCC diagnostic pop")
#else
# define YY_INITIAL_VALUE(Value) Value
#endif
#ifndef YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_END
#endif
#ifndef YY_INITIAL_VALUE
# define YY_INITIAL_VALUE(Value) /* Nothing. */
#endif

#if defined __cplusplus && defined __GNUC__ && ! defined __ICC && 6 <= __GNUC__
# define YY_IGNORE_USELESS_CAST_BEGIN                          \
    _Pragma ("GCC diagnostic push")                            \
    _Pragma ("GCC diagnostic ignored \"-Wuseless-cast\"")
# define YY_IGNORE_USELESS_CAST_END            \
    _Pragma ("GCC diagnostic pop")
#endif
#ifndef YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_END
#endif


#define YY_ASSERT(E) ((void) (0 && (E)))

#if !defined yyoverflow

/* The parser invokes alloca or malloc; define the necessary symbols.  */

# ifdef YYSTACK_USE_ALLOCA
#  if YYSTACK_USE_ALLOCA
#   ifdef __GNUC__
#    define YYSTACK_ALLOC __builtin_alloca
#   elif defined __BUILTIN_VA_ARG_INCR
#    include <alloca.h> /* INFRINGES ON USER NAME SPACE */
#   elif defined _AIX
#    define YYSTACK_ALLOC __alloca
#   elif defined _MSC_VER
#    include <malloc.h> /* INFRINGES ON USER NAME SPACE */
#    define alloca _alloca
#   else
#    define YYSTACK_ALLOC alloca
#    if ! defined _ALLOCA_H && ! defined EXIT_SUCCESS
#     include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
      /* Use EXIT_SUCCESS as a witness for stdlib.h.  */
#     ifndef EXIT_SUCCESS
#      define EXIT_SUCCESS 0
#     endif
#    endif
#   endif
#  endif
# endif

# ifdef YYSTACK_ALLOC
   /* Pacify GCC's 'empty if-body' warning.  */
#  define YYSTACK_FREE(Ptr) do { /* empty */; } while (0)
#  ifndef YYSTACK_ALLOC_MAXIMUM
    /* The OS might guarantee only one guard page at the bottom of the stack,
       and a page size can be as small as 4096 bytes.  So we cannot safely
       invoke alloca (N) if N exceeds 4096.  Use a slightly smaller number
       to allow for a few compiler-allocated temporary stack slots.  */
#   define YYSTACK_ALLOC_MAXIMUM 4032 /* reasonable circa 2006 */
#  endif
# else
#  define YYSTACK_ALLOC YYMALLOC
#  define YYSTACK_FREE YYFREE
#  ifndef YYSTACK_ALLOC_MAXIMUM
#   define YYSTACK_ALLOC_MAXIMUM YYSIZE_MAXIMUM
#  endif
#  if (defined __cplusplus && ! defined EXIT_SUCCESS \
       && ! ((defined YYMALLOC || defined malloc) \
             && (defined YYFREE || defined free)))
#   include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
#   ifndef EXIT_SUCCESS
#    define EXIT_SUCCESS 0
#   endif
#  endif
#  ifndef YYMALLOC
#   define YYMALLOC malloc
#   if ! defined malloc && ! defined EXIT_SUCCESS
void *malloc (YYSIZE_T); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
#  ifndef YYFREE
#   define YYFREE free
#   if ! defined free && ! defined EXIT_SUCCESS
void free (void *); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
# endif
#endif /* !defined yyoverflow */

#if (! defined yyoverflow \
     && (! defined __cplusplus \
         || (defined YYSTYPE_IS_TRIVIAL && YYSTYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  yy_state_t yyss_alloc;
  YYSTYPE yyvs_alloc;
};

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (YYSIZEOF (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (YYSIZEOF (yy_state_t) + YYSIZEOF (YYSTYPE)) \
      + YYSTACK_GAP_MAXIMUM)

# define YYCOPY_NEEDED 1

/* Relocate STACK from its old location to the new one.  The
   local variables YYSIZE and YYSTACKSIZE give the old and new number of
   elements in the stack, and YYPTR gives the new location of the
   stack.  Advance YYPTR to a properly aligned location for the next
   stack.  */
# define YYSTACK_RELOCATE(Stack_alloc, Stack)                           \
    do                                                                  \
      {                                                                 \
        YYPTRDIFF_T yynewbytes;                                         \
        YYCOPY (&yyptr->Stack_alloc, Stack, yysize);                    \
        Stack = &yyptr->Stack_alloc;                                    \
        yynewbytes = yystacksize * YYSIZEOF (*Stack) + YYSTACK_GAP_MAXIMUM; \
        yyptr += yynewbytes / YYSIZEOF (*yyptr);                        \
      }                                                                 \
    while (0)

#endif

#if defined YYCOPY_NEEDED && YYCOPY_NEEDED
/* Copy COUNT objects from SRC to DST.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined __GNUC__ && 1 < __GNUC__
#   define YYCOPY(Dst, Src, Count) \
      __builtin_memcpy (Dst, Src, YY_CAST (YYSIZE_T, (Count)) * sizeof (*(Src)))
#  else
#   define YYCOPY(Dst, Src, Count)              \
      do                                        \
        {                                       \
          YYPTRDIFF_T yyi;                      \
          for (yyi = 0; yyi < (Count); yyi++)   \
            (Dst)[yyi] = (Src)[yyi];            \
        }                                       \
      while (0)
#  endif
# endif
#endif /* !YYCOPY_NEEDED */

/* YYFINAL -- State number of the termination state.  */
#define YYFINAL  3
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   167

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  65
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  41
/* YYNRULES -- Number of rules.  */
#define YYNRULES  114
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  179

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   319


/* YYTRANSLATE(TOKEN-NUM) -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex, with out-of-bounds checking.  */
#define YYTRANSLATE(YYX)                                \
  (0 <= (YYX) && (YYX) <= YYMAXUTOK                     \
   ? YY_CAST (yysymbol_kind_t, yytranslate[YYX])        \
   : YYSYMBOL_YYUNDEF)

/* YYTRANSLATE[TOKEN-NUM] -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex.  */
static const yytype_int8 yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     1,     2,     3,     4,
       5,     6,     7,     8,     9,    10,    11,    12,    13,    14,
      15,    16,    17,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    61,    62,    63,    64
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,   147,   147,   152,   153,   158,   160,   162,   164,   166,
     170,   248,   257,   259,   261,   264,   266,   269,   272,   275,
     278,   281,   286,   288,   293,   298,   299,   303,   304,   305,
     306,   310,   314,   315,   319,   324,   336,   347,   359,   361,
     365,   378,   380,   384,   396,   398,   402,   407,   408,   412,
     415,   419,   421,   428,   438,   440,   444,   457,   474,   476,
     482,   486,   491,   493,   497,   506,   523,   525,   527,   534,
     541,   548,   554,   560,   566,   572,   578,   583,   585,   587,
     590,   592,   594,   599,   605,   611,   620,   636,   639,   640,
     645,   658,   664,   668,   669,   674,   681,   688,   697,   700,
     710,   717,   728,   736,   738,   743,   745,   747,   749,   750,
     755,   760,   766,   772,   778
};
#endif

/** Accessing symbol of state STATE.  */
#define YY_ACCESSING_SYMBOL(State) YY_CAST (yysymbol_kind_t, yystos[State])

#if YYDEBUG || 0
/* The user-facing name of the symbol whose (internal) number is
   YYSYMBOL.  No bounds checking.  */
static const char *yysymbol_name (yysymbol_kind_t yysymbol) YY_ATTRIBUTE_UNUSED;

/* YYTNAME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals.  */
static const char *const yytname[] =
{
  "\"end of file\"", "error", "\"invalid token\"", "ADDRMOD", "AND",
  "ANY", "ARGS", "AT", "BIN", "BUILDDIR", "COMMA", "CONFIG", "CONFIGDIR",
  "CONTROLLER", "CPU", "CSR", "DEVICE", "DISK", "DRIVE", "DST", "DUMPS",
  "EQUALS", "FLAGS", "IDENT", "INIT", "MACHINE", "MAJOR", "MASTER",
  "MAXUSERS", "MAXDSIZ", "MBA", "MBII", "MINOR", "MINUS", "NEXUS",
  "OBJECTDIR", "ON", "OPTIONS", "MAKEOPTIONS", "PRIORITY", "PROFILE",
  "PSEUDO_DEVICE", "ROOT", "SEMICOLON", "SIZE", "SLAVE", "SOURCEDIR",
  "SWAP", "TIMEZONE", "TRACE", "UBA", "VECTOR", "VME", "VME16D16",
  "VME24D16", "VME32D16", "VME16D32", "VME24D32", "VME32D32", "LUN",
  "SLOT", "TAPE", "ID", "NUMBER", "FPNUMBER", "$accept", "Configuration",
  "Many_specs", "Spec", "Config_spec", "System_spec", "System_id",
  "System_parameter_list", "System_parameter", "swap_spec",
  "swap_device_list", "swap_device", "swap_device_spec", "root_spec",
  "root_device_spec", "dump_spec", "dump_device_spec", "arg_spec",
  "arg_device_spec", "major_minor", "optional_on", "optional_size",
  "device_name", "Opt_list", "Option", "Opt_value", "Save_id",
  "Mkopt_list", "Mkoption", "Dev", "Device_spec", "Dev_name", "Init_dev",
  "Dev_info", "Con_info", "Info_list", "Info", "Value", "Int_spec",
  "Vec_spec", "Id_list", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-132)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-3)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
    -132,    35,     9,  -132,   -12,   -24,   -24,   -24,  -132,   -24,
    -132,  -132,   -22,   -24,  -132,    -6,   -24,   -24,   -24,  -132,
    -132,  -132,   -24,    16,  -132,  -132,    25,  -132,    22,    38,
    -132,  -132,  -132,  -132,  -132,    59,    92,  -132,    59,    59,
    -132,  -132,    59,  -132,  -132,    64,  -132,    57,    61,    77,
    -132,    92,  -132,  -132,    59,  -132,    55,    55,    55,    55,
      22,  -132,  -132,  -132,  -132,  -132,  -132,    58,     0,  -132,
    -132,  -132,  -132,  -132,  -132,  -132,  -132,  -132,  -132,  -132,
    -132,    46,     0,     0,     0,   -24,    31,    31,   -24,   -18,
       0,  -132,   -21,   -21,   -21,   -21,  -132,    54,    56,    65,
      66,   -24,  -132,    82,    45,  -132,  -132,  -132,  -132,  -132,
    -132,  -132,  -132,  -132,  -132,    68,   103,  -132,    69,  -132,
    -132,  -132,    71,  -132,  -132,  -132,  -132,  -132,  -132,   127,
    -132,    91,  -132,  -132,  -132,  -132,  -132,    85,    43,  -132,
      74,    75,    76,    78,    80,    88,    89,    93,    -9,  -132,
    -132,    95,   108,    96,   -21,    97,  -132,  -132,   -24,  -132,
    -132,  -132,  -132,  -132,  -132,  -132,  -132,  -132,    98,  -132,
    -132,  -132,    99,  -132,  -132,  -132,  -132,  -132,  -132
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_int8 yydefact[] =
{
       4,     0,     0,     1,     0,     0,     0,     0,    87,     0,
      87,    87,     0,     0,    87,     0,     0,     0,     0,    21,
      87,     8,     0,     0,    87,     3,     0,    15,    22,     0,
       9,    61,    17,    24,    18,    89,     0,    11,    89,    89,
      14,    10,    89,    16,    19,    12,    55,    56,    64,    13,
      63,     0,    20,     7,    89,     6,    48,    48,    48,    48,
      23,    26,    27,    28,    29,    30,     5,     0,   109,    94,
      67,    75,    66,    74,    68,    69,    70,    71,    72,    73,
      76,     0,   109,   109,   109,     0,    60,    60,     0,    82,
     109,    47,     0,     0,     0,     0,    25,     0,     0,     0,
       0,     0,    81,   105,    88,    86,    77,    79,    78,    54,
      58,    59,    57,    65,    62,     0,    83,    80,     0,    43,
      45,    44,    51,    40,    42,    41,    37,    39,    38,    31,
      33,    50,    36,    35,    92,    91,    90,   106,   111,   110,
       0,     0,     0,     0,     0,     0,     0,     0,     0,    93,
      84,     0,     0,    52,     0,     0,    34,   107,   113,   112,
     108,    98,   101,    95,    96,   100,    97,    99,     0,   103,
     102,    85,     0,    53,    32,    49,   114,   104,    46
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -132,  -132,  -132,  -132,  -132,  -132,  -132,  -132,   104,  -132,
    -132,     1,  -132,  -132,  -132,  -132,  -132,  -132,  -132,   -78,
      27,  -132,    32,  -132,    81,    72,    -5,  -132,    79,   -48,
    -132,    19,   143,    23,  -132,  -132,  -132,  -132,   -11,    28,
    -131
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_uint8 yydefgoto[] =
{
       0,     1,     2,    25,    26,    27,    28,    60,    61,    62,
     129,   130,   131,    63,   126,    64,   123,    65,   119,   132,
      92,   156,   133,    45,    46,   112,   122,    49,    50,    81,
      29,    35,    36,    68,    69,   104,   149,   170,   102,   103,
     139
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      32,    33,    34,    89,    37,   118,   115,   159,    41,    -2,
       4,    44,    47,    48,   120,   124,   127,    52,     5,    99,
       6,     7,     8,     9,   168,    10,    11,   176,    56,    38,
      39,    30,    12,    42,    13,     3,    14,    15,    31,   100,
      40,    31,    57,    54,    16,   116,    17,    18,   141,    19,
      20,   101,    21,   142,   169,    22,   148,    43,    23,    53,
     143,    82,    83,   144,    58,    84,    67,   145,    55,    59,
      24,   106,   107,   108,    85,    70,    71,    90,    86,   117,
      47,    66,    87,    48,    93,    94,    95,    88,    70,    71,
     146,    91,    97,   110,   111,    72,   138,    73,    74,    75,
      76,    77,    78,    79,   147,    31,   158,    80,    72,   105,
      73,    74,    75,    76,    77,    78,    79,   134,    98,   135,
      80,   140,    70,    71,   121,   125,   128,   151,   136,   137,
     150,   154,   152,   138,   153,   155,   101,   160,   161,   162,
     172,   163,    72,   164,    73,    74,    75,    76,    77,    78,
      79,   165,   166,   138,    80,   174,   167,   171,   173,   113,
     175,   177,   178,    51,    96,   157,   109,   114
};

static const yytype_uint8 yycheck[] =
{
       5,     6,     7,    51,     9,    26,    24,   138,    13,     0,
       1,    16,    17,    18,    92,    93,    94,    22,     9,    67,
      11,    12,    13,    14,    33,    16,    17,   158,     6,    10,
      11,    43,    23,    14,    25,     0,    27,    28,    62,    39,
      62,    62,    20,    24,    35,    63,    37,    38,     3,    40,
      41,    51,    43,     8,    63,    46,   104,    63,    49,    43,
      15,    38,    39,    18,    42,    42,     7,    22,    43,    47,
      61,    82,    83,    84,    10,    30,    31,    54,    21,    90,
      85,    43,    21,    88,    57,    58,    59,    10,    30,    31,
      45,    36,    34,    62,    63,    50,   101,    52,    53,    54,
      55,    56,    57,    58,    59,    62,    63,    62,    50,    63,
      52,    53,    54,    55,    56,    57,    58,    63,    60,    63,
      62,    39,    30,    31,    92,    93,    94,    24,    63,    63,
      62,     4,    63,   138,    63,    44,    51,    63,    63,    63,
      32,    63,    50,    63,    52,    53,    54,    55,    56,    57,
      58,    63,    63,   158,    62,   154,    63,    62,    62,    87,
      63,    63,    63,    20,    60,   137,    85,    88
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_int8 yystos[] =
{
       0,    66,    67,     0,     1,     9,    11,    12,    13,    14,
      16,    17,    23,    25,    27,    28,    35,    37,    38,    40,
      41,    43,    46,    49,    61,    68,    69,    70,    71,    95,
      43,    62,    91,    91,    91,    96,    97,    91,    96,    96,
      62,    91,    96,    63,    91,    88,    89,    91,    91,    92,
      93,    97,    91,    43,    96,    43,     6,    20,    42,    47,
      72,    73,    74,    78,    80,    82,    43,     7,    98,    99,
      30,    31,    50,    52,    53,    54,    55,    56,    57,    58,
      62,    94,    98,    98,    98,    10,    21,    21,    10,    94,
      98,    36,    85,    85,    85,    85,    73,    34,    60,    94,
      39,    51,   103,   104,   100,    63,   103,   103,   103,    89,
      62,    63,    90,    90,    93,    24,    63,   103,    26,    83,
      84,    87,    91,    81,    84,    87,    79,    84,    87,    75,
      76,    77,    84,    87,    63,    63,    63,    63,    91,   105,
      39,     3,     8,    15,    18,    22,    45,    59,    94,   101,
      62,    24,    63,    63,     4,    44,    86,   104,    63,   105,
      63,    63,    63,    63,    63,    63,    63,    63,    33,    63,
     102,    62,    32,    62,    76,    63,   105,    63,    63
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr1[] =
{
       0,    65,    66,    67,    67,    68,    68,    68,    68,    68,
      69,    69,    69,    69,    69,    69,    69,    69,    69,    69,
      69,    69,    70,    70,    71,    72,    72,    73,    73,    73,
      73,    74,    75,    75,    76,    77,    77,    78,    79,    79,
      80,    81,    81,    82,    83,    83,    84,    85,    85,    86,
      86,    87,    87,    87,    88,    88,    89,    89,    90,    90,
      90,    91,    92,    92,    93,    93,    94,    94,    94,    94,
      94,    94,    94,    94,    94,    94,    94,    95,    95,    95,
      95,    95,    95,    95,    95,    95,    96,    97,    98,    98,
      99,    99,    99,   100,   100,   101,   101,   101,   101,   101,
     101,   101,   101,   102,   102,   103,   103,   103,   103,   103,
     104,   105,   105,   105,   105
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     1,     2,     0,     2,     2,     2,     1,     2,
       2,     2,     2,     2,     2,     1,     2,     2,     2,     2,
       2,     1,     1,     2,     2,     2,     1,     1,     1,     1,
       1,     3,     3,     1,     2,     1,     1,     3,     1,     1,
       3,     1,     1,     3,     1,     1,     4,     1,     0,     2,
       0,     1,     2,     3,     3,     1,     1,     3,     1,     1,
       0,     1,     3,     1,     1,     3,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     4,     4,     4,
       4,     4,     3,     4,     5,     6,     3,     0,     2,     0,
       3,     3,     3,     2,     0,     2,     2,     2,     2,     2,
       2,     2,     2,     1,     2,     1,     2,     3,     3,     0,
       2,     1,     2,     2,     3
};


enum { YYENOMEM = -2 };

#define yyerrok         (yyerrstatus = 0)
#define yyclearin       (yychar = YYEMPTY)

#define YYACCEPT        goto yyacceptlab
#define YYABORT         goto yyabortlab
#define YYERROR         goto yyerrorlab
#define YYNOMEM         goto yyexhaustedlab


#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)                                    \
  do                                                              \
    if (yychar == YYEMPTY)                                        \
      {                                                           \
        yychar = (Token);                                         \
        yylval = (Value);                                         \
        YYPOPSTACK (yylen);                                       \
        yystate = *yyssp;                                         \
        goto yybackup;                                            \
      }                                                           \
    else                                                          \
      {                                                           \
        yyerror (YY_("syntax error: cannot back up")); \
        YYERROR;                                                  \
      }                                                           \
  while (0)

/* Backward compatibility with an undocumented macro.
   Use YYerror or YYUNDEF. */
#define YYERRCODE YYUNDEF


/* Enable debugging if requested.  */
#if YYDEBUG

# ifndef YYFPRINTF
#  include <stdio.h> /* INFRINGES ON USER NAME SPACE */
#  define YYFPRINTF fprintf
# endif

# define YYDPRINTF(Args)                        \
do {                                            \
  if (yydebug)                                  \
    YYFPRINTF Args;                             \
} while (0)




# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)                    \
do {                                                                      \
  if (yydebug)                                                            \
    {                                                                     \
      YYFPRINTF (stderr, "%s ", Title);                                   \
      yy_symbol_print (stderr,                                            \
                  Kind, Value); \
      YYFPRINTF (stderr, "\n");                                           \
    }                                                                     \
} while (0)


/*-----------------------------------.
| Print this symbol's value on YYO.  |
`-----------------------------------*/

static void
yy_symbol_value_print (FILE *yyo,
                       yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep)
{
  FILE *yyoutput = yyo;
  YY_USE (yyoutput);
  if (!yyvaluep)
    return;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}


/*---------------------------.
| Print this symbol on YYO.  |
`---------------------------*/

static void
yy_symbol_print (FILE *yyo,
                 yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep)
{
  YYFPRINTF (yyo, "%s %s (",
             yykind < YYNTOKENS ? "token" : "nterm", yysymbol_name (yykind));

  yy_symbol_value_print (yyo, yykind, yyvaluep);
  YYFPRINTF (yyo, ")");
}

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

static void
yy_stack_print (yy_state_t *yybottom, yy_state_t *yytop)
{
  YYFPRINTF (stderr, "Stack now");
  for (; yybottom <= yytop; yybottom++)
    {
      int yybot = *yybottom;
      YYFPRINTF (stderr, " %d", yybot);
    }
  YYFPRINTF (stderr, "\n");
}

# define YY_STACK_PRINT(Bottom, Top)                            \
do {                                                            \
  if (yydebug)                                                  \
    yy_stack_print ((Bottom), (Top));                           \
} while (0)


/*------------------------------------------------.
| Report that the YYRULE is going to be reduced.  |
`------------------------------------------------*/

static void
yy_reduce_print (yy_state_t *yyssp, YYSTYPE *yyvsp,
                 int yyrule)
{
  int yylno = yyrline[yyrule];
  int yynrhs = yyr2[yyrule];
  int yyi;
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %d):\n",
             yyrule - 1, yylno);
  /* The symbols being reduced.  */
  for (yyi = 0; yyi < yynrhs; yyi++)
    {
      YYFPRINTF (stderr, "   $%d = ", yyi + 1);
      yy_symbol_print (stderr,
                       YY_ACCESSING_SYMBOL (+yyssp[yyi + 1 - yynrhs]),
                       &yyvsp[(yyi + 1) - (yynrhs)]);
      YYFPRINTF (stderr, "\n");
    }
}

# define YY_REDUCE_PRINT(Rule)          \
do {                                    \
  if (yydebug)                          \
    yy_reduce_print (yyssp, yyvsp, Rule); \
} while (0)

/* Nonzero means print parse trace.  It is left uninitialized so that
   multiple parsers can coexist.  */
int yydebug;
#else /* !YYDEBUG */
# define YYDPRINTF(Args) ((void) 0)
# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)
# define YY_STACK_PRINT(Bottom, Top)
# define YY_REDUCE_PRINT(Rule)
#endif /* !YYDEBUG */


/* YYINITDEPTH -- initial size of the parser's stacks.  */
#ifndef YYINITDEPTH
# define YYINITDEPTH 200
#endif

/* YYMAXDEPTH -- maximum size the stacks can grow to (effective only
   if the built-in stack extension method is used).

   Do not make this value too large; the results are undefined if
   YYSTACK_ALLOC_MAXIMUM < YYSTACK_BYTES (YYMAXDEPTH)
   evaluated with infinite-precision integer arithmetic.  */

#ifndef YYMAXDEPTH
# define YYMAXDEPTH 10000
#endif






/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

static void
yydestruct (const char *yymsg,
            yysymbol_kind_t yykind, YYSTYPE *yyvaluep)
{
  YY_USE (yyvaluep);
  if (!yymsg)
    yymsg = "Deleting";
  YY_SYMBOL_PRINT (yymsg, yykind, yyvaluep, yylocationp);

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}


/* Lookahead token kind.  */
int yychar;

/* The semantic value of the lookahead symbol.  */
YYSTYPE yylval;
/* Number of syntax errors so far.  */
int yynerrs;




/*----------.
| yyparse.  |
`----------*/

int
yyparse (void)
{
    yy_state_fast_t yystate = 0;
    /* Number of tokens to shift before error messages enabled.  */
    int yyerrstatus = 0;

    /* Refer to the stacks through separate pointers, to allow yyoverflow
       to reallocate them elsewhere.  */

    /* Their size.  */
    YYPTRDIFF_T yystacksize = YYINITDEPTH;

    /* The state stack: array, bottom, top.  */
    yy_state_t yyssa[YYINITDEPTH];
    yy_state_t *yyss = yyssa;
    yy_state_t *yyssp = yyss;

    /* The semantic value stack: array, bottom, top.  */
    YYSTYPE yyvsa[YYINITDEPTH];
    YYSTYPE *yyvs = yyvsa;
    YYSTYPE *yyvsp = yyvs;

  int yyn;
  /* The return value of yyparse.  */
  int yyresult;
  /* Lookahead symbol kind.  */
  yysymbol_kind_t yytoken = YYSYMBOL_YYEMPTY;
  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;



#define YYPOPSTACK(N)   (yyvsp -= (N), yyssp -= (N))

  /* The number of symbols on the RHS of the reduced rule.
     Keep to zero when no symbol should be popped.  */
  int yylen = 0;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yychar = YYEMPTY; /* Cause a token to be read.  */

  goto yysetstate;


/*------------------------------------------------------------.
| yynewstate -- push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed.  So pushing a state here evens the stacks.  */
  yyssp++;


/*--------------------------------------------------------------------.
| yysetstate -- set current state (the top of the stack) to yystate.  |
`--------------------------------------------------------------------*/
yysetstate:
  YYDPRINTF ((stderr, "Entering state %d\n", yystate));
  YY_ASSERT (0 <= yystate && yystate < YYNSTATES);
  YY_IGNORE_USELESS_CAST_BEGIN
  *yyssp = YY_CAST (yy_state_t, yystate);
  YY_IGNORE_USELESS_CAST_END
  YY_STACK_PRINT (yyss, yyssp);

  if (yyss + yystacksize - 1 <= yyssp)
#if !defined yyoverflow && !defined YYSTACK_RELOCATE
    YYNOMEM;
#else
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYPTRDIFF_T yysize = yyssp - yyss + 1;

# if defined yyoverflow
      {
        /* Give user a chance to reallocate the stack.  Use copies of
           these so that the &'s don't force the real ones into
           memory.  */
        yy_state_t *yyss1 = yyss;
        YYSTYPE *yyvs1 = yyvs;

        /* Each stack pointer address is followed by the size of the
           data in use in that stack, in bytes.  This used to be a
           conditional around just the two extra args, but that might
           be undefined if yyoverflow is a macro.  */
        yyoverflow (YY_("memory exhausted"),
                    &yyss1, yysize * YYSIZEOF (*yyssp),
                    &yyvs1, yysize * YYSIZEOF (*yyvsp),
                    &yystacksize);
        yyss = yyss1;
        yyvs = yyvs1;
      }
# else /* defined YYSTACK_RELOCATE */
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
        YYNOMEM;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
        yystacksize = YYMAXDEPTH;

      {
        yy_state_t *yyss1 = yyss;
        union yyalloc *yyptr =
          YY_CAST (union yyalloc *,
                   YYSTACK_ALLOC (YY_CAST (YYSIZE_T, YYSTACK_BYTES (yystacksize))));
        if (! yyptr)
          YYNOMEM;
        YYSTACK_RELOCATE (yyss_alloc, yyss);
        YYSTACK_RELOCATE (yyvs_alloc, yyvs);
#  undef YYSTACK_RELOCATE
        if (yyss1 != yyssa)
          YYSTACK_FREE (yyss1);
      }
# endif

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;

      YY_IGNORE_USELESS_CAST_BEGIN
      YYDPRINTF ((stderr, "Stack size increased to %ld\n",
                  YY_CAST (long, yystacksize)));
      YY_IGNORE_USELESS_CAST_END

      if (yyss + yystacksize - 1 <= yyssp)
        YYABORT;
    }
#endif /* !defined yyoverflow && !defined YYSTACK_RELOCATE */


  if (yystate == YYFINAL)
    YYACCEPT;

  goto yybackup;


/*-----------.
| yybackup.  |
`-----------*/
yybackup:
  /* Do appropriate processing given the current state.  Read a
     lookahead token if we need one and don't already have one.  */

  /* First try to decide what to do without reference to lookahead token.  */
  yyn = yypact[yystate];
  if (yypact_value_is_default (yyn))
    goto yydefault;

  /* Not known => get a lookahead token if don't already have one.  */

  /* YYCHAR is either empty, or end-of-input, or a valid lookahead.  */
  if (yychar == YYEMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token\n"));
      yychar = yylex ();
    }

  if (yychar <= YYEOF)
    {
      yychar = YYEOF;
      yytoken = YYSYMBOL_YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else if (yychar == YYerror)
    {
      /* The scanner already issued an error message, process directly
         to error recovery.  But do not keep the error token as
         lookahead, it is too special and may lead us to an endless
         loop in error recovery. */
      yychar = YYUNDEF;
      yytoken = YYSYMBOL_YYerror;
      goto yyerrlab1;
    }
  else
    {
      yytoken = YYTRANSLATE (yychar);
      YY_SYMBOL_PRINT ("Next token is", yytoken, &yylval, &yylloc);
    }

  /* If the proper action on seeing token YYTOKEN is to reduce or to
     detect an error, take that action.  */
  yyn += yytoken;
  if (yyn < 0 || YYLAST < yyn || yycheck[yyn] != yytoken)
    goto yydefault;
  yyn = yytable[yyn];
  if (yyn <= 0)
    {
      if (yytable_value_is_error (yyn))
        goto yyerrlab;
      yyn = -yyn;
      goto yyreduce;
    }

  /* Count tokens shifted since error; after three, turn off error
     status.  */
  if (yyerrstatus)
    yyerrstatus--;

  /* Shift the lookahead token.  */
  YY_SYMBOL_PRINT ("Shifting", yytoken, &yylval, &yylloc);
  yystate = yyn;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END

  /* Discard the shifted token.  */
  yychar = YYEMPTY;
  goto yynewstate;


/*-----------------------------------------------------------.
| yydefault -- do the default action for the current state.  |
`-----------------------------------------------------------*/
yydefault:
  yyn = yydefact[yystate];
  if (yyn == 0)
    goto yyerrlab;
  goto yyreduce;


/*-----------------------------.
| yyreduce -- do a reduction.  |
`-----------------------------*/
yyreduce:
  /* yyn is the number of a rule to reduce with.  */
  yylen = yyr2[yyn];

  /* If YYLEN is nonzero, implement the default value of the action:
     '$$ = $1'.

     Otherwise, the following line sets YYVAL to garbage.
     This behavior is undocumented and Bison
     users should not rely upon it.  Assigning to YYVAL
     unconditionally makes the parser a bit smaller, and it avoids a
     GCC warning that YYVAL may be used uninitialized.  */
  yyval = yyvsp[1-yylen];


  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
  case 2: /* Configuration: Many_specs  */
#line 148 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { verifysystemspecs(); }
#line 1326 "parser.c"
    break;

  case 5: /* Spec: Device_spec SEMICOLON  */
#line 159 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { newdev(&cur); }
#line 1332 "parser.c"
    break;

  case 7: /* Spec: TRACE SEMICOLON  */
#line 163 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { do_trace = !do_trace; }
#line 1338 "parser.c"
    break;

  case 10: /* Config_spec: MACHINE Save_id  */
#line 171 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
            {
		if (!strcmp((yyvsp[0].str), "vax")) {
			machine = MACHINE_VAX;
			machinename = "vax";
		} else if (!strcmp((yyvsp[0].str), "sun")) {
			/* default to Sun 3 */
			machine = MACHINE_SUN3;
			machinename = "sun3";
		} else if (!strcmp((yyvsp[0].str), "sun2")) {
			machine = MACHINE_SUN2;
			machinename = "sun2";
		} else if (!strcmp((yyvsp[0].str), "sun3")) {
			machine = MACHINE_SUN3;
			machinename = "sun3";
		} else if (!strcmp((yyvsp[0].str), "sun4")) {
			machine = MACHINE_SUN4;
			machinename = "sun4";
		} else if (!strcmp((yyvsp[0].str), "romp")) {
			machine = MACHINE_ROMP;
			machinename = "romp";
		} else if (!strcmp((yyvsp[0].str), "ca")) {
			machine = MACHINE_ROMP;
			machinename = "ca";
		} else if (!strcmp((yyvsp[0].str), "mmax")) {
			machine = MACHINE_MMAX;
			machinename = "mmax";
		} else if (!strcmp((yyvsp[0].str), "sqt")) {
			machine = MACHINE_SQT;
			machinename = "sqt";
		} else if (!strcmp((yyvsp[0].str), "i")) {
			machine = MACHINE_I386;
			machinename = "i386";
		} else if (!strcmp((yyvsp[0].str), "i386")) {
			machine = MACHINE_I386;
			machinename = "i386";
		} else if (!strcmp((yyvsp[0].str), "ix")) {
			machine = MACHINE_IX;
			machinename = "ix";
		} else if (!strcmp((yyvsp[0].str), "mipsy")) {
			machine = MACHINE_MIPSY;
			machinename = "mipsy";
		} else if (!strcmp((yyvsp[0].str), "mips")) {
			machine = MACHINE_MIPS;
			machinename = "mips";
		} else if (!strcmp((yyvsp[0].str), "i860")) {
			machine = MACHINE_I860;
			machinename = "i860";
		} else if (!strcmp((yyvsp[0].str), "m68k")) {
			machine = MACHINE_M68K;
			machinename = "m68k";
		} else if (!strcmp((yyvsp[0].str), "m88k")) {
			machine = MACHINE_M88K;
			machinename = "m88k";
		} else if (!strcmp((yyvsp[0].str), "m98k")) {
			machine = MACHINE_M98K;
			machinename = "m98k";
		} else if (!strcmp((yyvsp[0].str), "hppa")) {
			machine = MACHINE_HPPA;
			machinename = "hppa";
		} else if (!strcmp((yyvsp[0].str), "sparc")) {
			machine = MACHINE_SPARC;
			machinename = "sparc";
		} else if (!strcmp((yyvsp[0].str), "ppc")) {
			machine = MACHINE_PPC;
			machinename = "ppc";
		} else if (!strcmp((yyvsp[0].str), "arm64")) {
			machine = MACHINE_ARM64;
			machinename = "arm64";
		} else if (!strcmp((yyvsp[0].str), "arm")) {
			machine = MACHINE_ARM;
			machinename = "arm";
		} else if (!strcmp((yyvsp[0].str), "x86_64")) {
			machine = MACHINE_X86_64;
			machinename = "x86_64";
		} else
			yyerror("Unknown machine type");
	      }
#line 1420 "parser.c"
    break;

  case 11: /* Config_spec: CPU Save_id  */
#line 249 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct cputype *cp =
		    (struct cputype *)malloc(sizeof (struct cputype));
		cp->cpu_name = ns((yyvsp[0].str));
		cp->cpu_next = cputype;
		cputype = cp;
		free(temp_id);
	      }
#line 1433 "parser.c"
    break;

  case 14: /* Config_spec: IDENT ID  */
#line 262 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { ident = ns((yyvsp[0].str)); }
#line 1439 "parser.c"
    break;

  case 16: /* Config_spec: MAXUSERS NUMBER  */
#line 267 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { maxusers = (yyvsp[0].val); }
#line 1445 "parser.c"
    break;

  case 17: /* Config_spec: BUILDDIR Save_id  */
#line 270 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { build_directory = ns((yyvsp[0].str)); }
#line 1451 "parser.c"
    break;

  case 18: /* Config_spec: CONFIGDIR Save_id  */
#line 273 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { config_directory = ns((yyvsp[0].str)); }
#line 1457 "parser.c"
    break;

  case 19: /* Config_spec: OBJECTDIR Save_id  */
#line 276 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { object_directory = ns((yyvsp[0].str)); }
#line 1463 "parser.c"
    break;

  case 20: /* Config_spec: SOURCEDIR Save_id  */
#line 279 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { source_directory = ns((yyvsp[0].str)); }
#line 1469 "parser.c"
    break;

  case 21: /* Config_spec: PROFILE  */
#line 282 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { profiling++; }
#line 1475 "parser.c"
    break;

  case 22: /* System_spec: System_id  */
#line 287 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { checksystemspec(*confp); }
#line 1481 "parser.c"
    break;

  case 23: /* System_spec: System_id System_parameter_list  */
#line 289 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { checksystemspec(*confp); }
#line 1487 "parser.c"
    break;

  case 24: /* System_id: CONFIG Save_id  */
#line 294 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { mkconf((yyvsp[0].str)); }
#line 1493 "parser.c"
    break;

  case 34: /* swap_device: swap_device_spec optional_size  */
#line 320 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { mkswap(*confp, (yyvsp[-1].file), (yyvsp[0].val)); }
#line 1499 "parser.c"
    break;

  case 35: /* swap_device_spec: device_name  */
#line 325 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			struct file_list *fl = newswap();

			if (eq((yyvsp[0].str), "generic"))
				fl->f_fn = (yyvsp[0].str);
			else {
				fl->f_swapdev = nametodev((yyvsp[0].str), 0, 'b');
				fl->f_fn = devtoname(fl->f_swapdev);
			}
			(yyval.file) = fl;
		}
#line 1515 "parser.c"
    break;

  case 36: /* swap_device_spec: major_minor  */
#line 337 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			struct file_list *fl = newswap();

			fl->f_swapdev = (yyvsp[0].val);
			fl->f_fn = devtoname((yyvsp[0].val));
			(yyval.file) = fl;
		}
#line 1527 "parser.c"
    break;

  case 37: /* root_spec: ROOT optional_on root_device_spec  */
#line 348 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			struct file_list *fl = *confp;

			if (fl && fl->f_rootdev != NODEV)
				yyerror("extraneous root device specification");
			else
				fl->f_rootdev = (yyvsp[0].val);
		}
#line 1540 "parser.c"
    break;

  case 38: /* root_device_spec: device_name  */
#line 360 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { (yyval.val) = nametodev((yyvsp[0].str), 0, 'a'); }
#line 1546 "parser.c"
    break;

  case 40: /* dump_spec: DUMPS optional_on dump_device_spec  */
#line 366 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			struct file_list *fl = *confp;

			if (fl && fl->f_dumpdev != NODEV)
				yyerror("extraneous dump device specification");
			else
				fl->f_dumpdev = (yyvsp[0].val);
		}
#line 1559 "parser.c"
    break;

  case 41: /* dump_device_spec: device_name  */
#line 379 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { (yyval.val) = nametodev((yyvsp[0].str), 0, 'b'); }
#line 1565 "parser.c"
    break;

  case 43: /* arg_spec: ARGS optional_on arg_device_spec  */
#line 385 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			struct file_list *fl = *confp;

			if (fl && fl->f_argdev != NODEV)
				yyerror("extraneous arg device specification");
			else
				fl->f_argdev = (yyvsp[0].val);
		}
#line 1578 "parser.c"
    break;

  case 44: /* arg_device_spec: device_name  */
#line 397 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { (yyval.val) = nametodev((yyvsp[0].str), 0, 'b'); }
#line 1584 "parser.c"
    break;

  case 46: /* major_minor: MAJOR NUMBER MINOR NUMBER  */
#line 403 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { (yyval.val) = makedev((yyvsp[-2].val), (yyvsp[0].val)); }
#line 1590 "parser.c"
    break;

  case 49: /* optional_size: SIZE NUMBER  */
#line 413 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.val) = (yyvsp[0].val); }
#line 1596 "parser.c"
    break;

  case 50: /* optional_size: %empty  */
#line 415 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.val) = 0; }
#line 1602 "parser.c"
    break;

  case 51: /* device_name: Save_id  */
#line 420 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                { (yyval.str) = (yyvsp[0].str); }
#line 1608 "parser.c"
    break;

  case 52: /* device_name: Save_id NUMBER  */
#line 422 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			char buf[80];

			(void) sprintf(buf, "%s%d", (yyvsp[-1].str), (yyvsp[0].val));
			(yyval.str) = ns(buf); free((yyvsp[-1].str));
		}
#line 1619 "parser.c"
    break;

  case 53: /* device_name: Save_id NUMBER ID  */
#line 429 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
			char buf[80];

			(void) sprintf(buf, "%s%d%s", (yyvsp[-2].str), (yyvsp[-1].val), (yyvsp[0].str));
			(yyval.str) = ns(buf); free((yyvsp[-2].str));
		}
#line 1630 "parser.c"
    break;

  case 56: /* Option: Save_id  */
#line 445 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct opt *op = (struct opt *)malloc(sizeof (struct opt));
		op->op_name = ns((yyvsp[0].str));
		op->op_next = (struct opt *) 0;
		op->op_value = 0;
		if (opt == (struct opt *) 0)
			opt = op;
		else
			opt_tail->op_next = op;
		opt_tail = op;
		free(temp_id);
	      }
#line 1647 "parser.c"
    break;

  case 57: /* Option: Save_id EQUALS Opt_value  */
#line 458 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct opt *op = (struct opt *)malloc(sizeof (struct opt));
		op->op_name = ns((yyvsp[-2].str));
		op->op_next = (struct opt *) 0;
		op->op_value = ns((yyvsp[0].str));
		if (opt == (struct opt *) 0)
			opt = op;
		else
			opt_tail->op_next = op;
		opt_tail = op;
		free(temp_id);
		if (val_id)
			free(val_id);
	      }
#line 1666 "parser.c"
    break;

  case 58: /* Opt_value: ID  */
#line 475 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = val_id = ns((yyvsp[0].str)); }
#line 1672 "parser.c"
    break;

  case 59: /* Opt_value: NUMBER  */
#line 477 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { char nb[16];
	          (void) sprintf(nb, "%u", (yyvsp[0].val));
	      	  (yyval.str) = val_id = ns(nb);
	      }
#line 1681 "parser.c"
    break;

  case 60: /* Opt_value: %empty  */
#line 482 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = val_id = ns(""); }
#line 1687 "parser.c"
    break;

  case 61: /* Save_id: ID  */
#line 487 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = temp_id = ns((yyvsp[0].str)); }
#line 1693 "parser.c"
    break;

  case 64: /* Mkoption: Save_id  */
#line 498 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct opt *op = (struct opt *)malloc(sizeof (struct opt));
		op->op_name = ns((yyvsp[0].str));
		op->op_next =  (struct opt *) 0;
		op->op_value = 0;
		mkopt = op;
		free(temp_id);
	      }
#line 1706 "parser.c"
    break;

  case 65: /* Mkoption: Save_id EQUALS Opt_value  */
#line 507 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct opt *op = (struct opt *)malloc(sizeof (struct opt));
		op->op_name = ns((yyvsp[-2].str));
		op->op_next =  (struct opt *) 0;
		op->op_value = ns((yyvsp[0].str));
		if (mkopt == (struct opt *) 0)
			mkopt = op;
		else
			mkopt_tail->op_next = op;
		mkopt_tail = op;
		free(temp_id);
		if (val_id)
			free(val_id);
	      }
#line 1725 "parser.c"
    break;

  case 66: /* Dev: UBA  */
#line 524 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = ns("uba"); }
#line 1731 "parser.c"
    break;

  case 67: /* Dev: MBA  */
#line 526 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = ns("mba"); }
#line 1737 "parser.c"
    break;

  case 68: /* Dev: VME16D16  */
#line 528 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SUN2 && machine != MACHINE_SUN3
		    && machine != MACHINE_SUN4)
			yyerror("wrong machine type for vme16d16");
		(yyval.str) = ns("vme16d16");
		}
#line 1748 "parser.c"
    break;

  case 69: /* Dev: VME24D16  */
#line 535 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SUN2 && machine != MACHINE_SUN3
		    && machine != MACHINE_SUN4)
			yyerror("wrong machine type for vme24d16");
			(yyval.str) = ns("vme24d16");
		}
#line 1759 "parser.c"
    break;

  case 70: /* Dev: VME32D16  */
#line 542 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SUN3 && machine != MACHINE_SUN4)

                        yyerror("wrong machine type for vme32d16");
                (yyval.str) = ns("vme32d16");
                }
#line 1770 "parser.c"
    break;

  case 71: /* Dev: VME16D32  */
#line 549 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
                if (machine != MACHINE_SUN3  && machine != MACHINE_SUN4)
                        yyerror("wrong machine type for vme16d32");
                (yyval.str) = ns("vme16d32");
                }
#line 1780 "parser.c"
    break;

  case 72: /* Dev: VME24D32  */
#line 555 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SUN3 && machine != MACHINE_SUN4)
			yyerror("wrong machine type for vme24d32");
		(yyval.str) = ns("vme24d32");
		}
#line 1790 "parser.c"
    break;

  case 73: /* Dev: VME32D32  */
#line 561 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SUN3 && machine != MACHINE_SUN4)
			yyerror("wrong machine type for vme32d32");
		(yyval.str) = ns("vme32d32");
		}
#line 1800 "parser.c"
    break;

  case 74: /* Dev: VME  */
#line 567 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_MIPSY && machine != MACHINE_MIPS)
			yyerror("wrong machine type for vme");
			(yyval.str) = ns("vme");
		}
#line 1810 "parser.c"
    break;

  case 75: /* Dev: MBII  */
#line 573 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_MIPSY && machine != MACHINE_MIPS)
			yyerror("wrong machine type for mbii");
			(yyval.str) = ns("mbii");
		}
#line 1820 "parser.c"
    break;

  case 76: /* Dev: ID  */
#line 579 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.str) = ns((yyvsp[0].str)); }
#line 1826 "parser.c"
    break;

  case 77: /* Device_spec: DEVICE Dev_name Dev_info Int_spec  */
#line 584 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_type = DEVICE; }
#line 1832 "parser.c"
    break;

  case 78: /* Device_spec: MASTER Dev_name Dev_info Int_spec  */
#line 586 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_type = MASTER; }
#line 1838 "parser.c"
    break;

  case 79: /* Device_spec: DISK Dev_name Dev_info Int_spec  */
#line 588 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_dk = 1; cur.d_type = DEVICE; }
#line 1844 "parser.c"
    break;

  case 80: /* Device_spec: TAPE Dev_name Dev_info Int_spec  */
#line 591 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_type = DEVICE; }
#line 1850 "parser.c"
    break;

  case 81: /* Device_spec: CONTROLLER Dev_name Dev_info Int_spec  */
#line 593 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_type = CONTROLLER; }
#line 1856 "parser.c"
    break;

  case 82: /* Device_spec: PSEUDO_DEVICE Init_dev Dev  */
#line 595 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_name = (yyvsp[0].str);
		cur.d_type = PSEUDO_DEVICE;
		}
#line 1865 "parser.c"
    break;

  case 83: /* Device_spec: PSEUDO_DEVICE Init_dev Dev NUMBER  */
#line 600 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_name = (yyvsp[-1].str);
		cur.d_type = PSEUDO_DEVICE;
		cur.d_slave = (yyvsp[0].val);
		}
#line 1875 "parser.c"
    break;

  case 84: /* Device_spec: PSEUDO_DEVICE Init_dev Dev INIT ID  */
#line 606 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_name = (yyvsp[-2].str);
		cur.d_type = PSEUDO_DEVICE;
		cur.d_init = ns((yyvsp[0].str));
		}
#line 1885 "parser.c"
    break;

  case 85: /* Device_spec: PSEUDO_DEVICE Init_dev Dev NUMBER INIT ID  */
#line 612 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_name = (yyvsp[-3].str);
		cur.d_type = PSEUDO_DEVICE;
		cur.d_slave = (yyvsp[-2].val);
		cur.d_init = ns((yyvsp[0].str));
		}
#line 1896 "parser.c"
    break;

  case 86: /* Dev_name: Init_dev Dev NUMBER  */
#line 621 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_name = (yyvsp[-1].str);
		if (eq((yyvsp[-1].str), "mba"))
			seen_mba = 1;
		else if (eq((yyvsp[-1].str), "uba"))
			seen_uba = 1;
		else if (eq((yyvsp[-1].str), "mbii"))
			seen_mbii = 1;
		else if (eq((yyvsp[-1].str), "vme"))
			seen_vme = 1;
		cur.d_unit = (yyvsp[0].val);
		}
#line 1913 "parser.c"
    break;

  case 87: /* Init_dev: %empty  */
#line 636 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { init_dev(&cur); }
#line 1919 "parser.c"
    break;

  case 90: /* Con_info: AT Dev NUMBER  */
#line 646 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (eq(cur.d_name, "mba") || eq(cur.d_name, "uba")
		    || eq(cur.d_name, "mbii") || eq(cur.d_name, "vme")) {
			(void) sprintf(errbuf,
			    "%s must be connected to a nexus", cur.d_name);
			yyerror(errbuf);
		}
		cur.d_conn = dconnect((yyvsp[-1].str), (yyvsp[0].val));
		if (machine == MACHINE_SQT)
			dev_param(&cur, "index", cur.d_unit);
		}
#line 1935 "parser.c"
    break;

  case 91: /* Con_info: AT SLOT NUMBER  */
#line 659 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { 
		check_slot(&cur, (yyvsp[0].val));
		cur.d_addr = (yyvsp[0].val);
		cur.d_conn = TO_SLOT; 
		 }
#line 1945 "parser.c"
    break;

  case 92: /* Con_info: AT NEXUS NUMBER  */
#line 665 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { check_nexus(&cur, (yyvsp[0].val)); cur.d_conn = TO_NEXUS; }
#line 1951 "parser.c"
    break;

  case 95: /* Info: CSR NUMBER  */
#line 675 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_addr = (yyvsp[0].val);
		if (machine == MACHINE_SQT) {
			dev_param(&cur, "csr", (yyvsp[0].val));
		}
		}
#line 1962 "parser.c"
    break;

  case 96: /* Info: DRIVE NUMBER  */
#line 682 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
			cur.d_drive = (yyvsp[0].val);
			if (machine == MACHINE_SQT) {
				dev_param(&cur, "drive", (yyvsp[0].val));
			}
		}
#line 1973 "parser.c"
    break;

  case 97: /* Info: SLAVE NUMBER  */
#line 689 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (cur.d_conn != 0 && cur.d_conn != TO_NEXUS &&
		    cur.d_conn->d_type == MASTER)
			cur.d_slave = (yyvsp[0].val);
		else
			yyerror("can't specify slave--not to master");
		}
#line 1985 "parser.c"
    break;

  case 98: /* Info: ADDRMOD NUMBER  */
#line 698 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_addrmod = (yyvsp[0].val); }
#line 1991 "parser.c"
    break;

  case 99: /* Info: LUN NUMBER  */
#line 701 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if ((cur.d_conn != 0) && (cur.d_conn != TO_SLOT) &&
			(cur.d_conn->d_type == CONTROLLER)) {
			cur.d_addr = (yyvsp[0].val); 
		}
		else {
			yyerror("device requires controller card");
		    }
		}
#line 2005 "parser.c"
    break;

  case 100: /* Info: FLAGS NUMBER  */
#line 711 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		cur.d_flags = (yyvsp[0].val);
		if (machine == MACHINE_SQT) {
			dev_param(&cur, "flags", (yyvsp[0].val));
		}
	      }
#line 2016 "parser.c"
    break;

  case 101: /* Info: BIN NUMBER  */
#line 718 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { 
		 if (machine != MACHINE_SQT)
			yyerror("bin specification only valid on Sequent Balance");
		 if ((yyvsp[0].val) < 1 || (yyvsp[0].val) > 7)  
			yyerror("bogus bin number");
		 else {
			cur.d_bin = (yyvsp[0].val);
			dev_param(&cur, "bin", (yyvsp[0].val));
		}
	       }
#line 2031 "parser.c"
    break;

  case 102: /* Info: Dev Value  */
#line 729 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		if (machine != MACHINE_SQT)
			yyerror("bad device spec");
		dev_param(&cur, (yyvsp[-1].str), (yyvsp[0].val));
		}
#line 2041 "parser.c"
    break;

  case 104: /* Value: MINUS NUMBER  */
#line 739 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { (yyval.val) = -((yyvsp[0].val)); }
#line 2047 "parser.c"
    break;

  case 105: /* Int_spec: Vec_spec  */
#line 744 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_pri = 0; }
#line 2053 "parser.c"
    break;

  case 106: /* Int_spec: PRIORITY NUMBER  */
#line 746 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_pri = (yyvsp[0].val); }
#line 2059 "parser.c"
    break;

  case 107: /* Int_spec: PRIORITY NUMBER Vec_spec  */
#line 748 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_pri = (yyvsp[-1].val); }
#line 2065 "parser.c"
    break;

  case 108: /* Int_spec: Vec_spec PRIORITY NUMBER  */
#line 750 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_pri = (yyvsp[0].val); }
#line 2071 "parser.c"
    break;

  case 110: /* Vec_spec: VECTOR Id_list  */
#line 756 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              { cur.d_vec = (yyvsp[0].lst); }
#line 2077 "parser.c"
    break;

  case 111: /* Id_list: Save_id  */
#line 761 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct idlst *a = (struct idlst *)malloc(sizeof(struct idlst));
		a->id = (yyvsp[0].str); a->id_next = 0; (yyval.lst) = a;
		a->id_vec = 0;
		}
#line 2087 "parser.c"
    break;

  case 112: /* Id_list: Save_id Id_list  */
#line 767 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
                {
		struct idlst *a = (struct idlst *)malloc(sizeof(struct idlst));
	        a->id = (yyvsp[-1].str); a->id_next = (yyvsp[0].lst); (yyval.lst) = a;
		a->id_vec = 0;
		}
#line 2097 "parser.c"
    break;

  case 113: /* Id_list: Save_id NUMBER  */
#line 773 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct idlst *a = (struct idlst *)malloc(sizeof(struct idlst));
		a->id_next = 0; a->id = (yyvsp[-1].str); (yyval.lst) = a;
		a->id_vec = (yyvsp[0].val);
		}
#line 2107 "parser.c"
    break;

  case 114: /* Id_list: Save_id NUMBER Id_list  */
#line 779 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"
              {
		struct idlst *a = (struct idlst *)malloc(sizeof(struct idlst));
		a->id_next = (yyvsp[0].lst); a->id = (yyvsp[-2].str); (yyval.lst) = a;
		a->id_vec = (yyvsp[-1].val);
		}
#line 2117 "parser.c"
    break;


#line 2121 "parser.c"

      default: break;
    }
  /* User semantic actions sometimes alter yychar, and that requires
     that yytoken be updated with the new translation.  We take the
     approach of translating immediately before every use of yytoken.
     One alternative is translating here after every semantic action,
     but that translation would be missed if the semantic action invokes
     YYABORT, YYACCEPT, or YYERROR immediately after altering yychar or
     if it invokes YYBACKUP.  In the case of YYABORT or YYACCEPT, an
     incorrect destructor might then be invoked immediately.  In the
     case of YYERROR or YYBACKUP, subsequent parser actions might lead
     to an incorrect destructor call or verbose syntax error message
     before the lookahead is translated.  */
  YY_SYMBOL_PRINT ("-> $$ =", YY_CAST (yysymbol_kind_t, yyr1[yyn]), &yyval, &yyloc);

  YYPOPSTACK (yylen);
  yylen = 0;

  *++yyvsp = yyval;

  /* Now 'shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */
  {
    const int yylhs = yyr1[yyn] - YYNTOKENS;
    const int yyi = yypgoto[yylhs] + *yyssp;
    yystate = (0 <= yyi && yyi <= YYLAST && yycheck[yyi] == *yyssp
               ? yytable[yyi]
               : yydefgoto[yylhs]);
  }

  goto yynewstate;


/*--------------------------------------.
| yyerrlab -- here on detecting error.  |
`--------------------------------------*/
yyerrlab:
  /* Make sure we have latest lookahead translation.  See comments at
     user semantic actions for why this is necessary.  */
  yytoken = yychar == YYEMPTY ? YYSYMBOL_YYEMPTY : YYTRANSLATE (yychar);
  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
      yyerror (YY_("syntax error"));
    }

  if (yyerrstatus == 3)
    {
      /* If just tried and failed to reuse lookahead token after an
         error, discard it.  */

      if (yychar <= YYEOF)
        {
          /* Return failure if at end of input.  */
          if (yychar == YYEOF)
            YYABORT;
        }
      else
        {
          yydestruct ("Error: discarding",
                      yytoken, &yylval);
          yychar = YYEMPTY;
        }
    }

  /* Else will try to reuse lookahead token after shifting the error
     token.  */
  goto yyerrlab1;


/*---------------------------------------------------.
| yyerrorlab -- error raised explicitly by YYERROR.  |
`---------------------------------------------------*/
yyerrorlab:
  /* Pacify compilers when the user code never invokes YYERROR and the
     label yyerrorlab therefore never appears in user code.  */
  if (0)
    YYERROR;
  ++yynerrs;

  /* Do not reclaim the symbols of the rule whose action triggered
     this YYERROR.  */
  YYPOPSTACK (yylen);
  yylen = 0;
  YY_STACK_PRINT (yyss, yyssp);
  yystate = *yyssp;
  goto yyerrlab1;


/*-------------------------------------------------------------.
| yyerrlab1 -- common code for both syntax error and YYERROR.  |
`-------------------------------------------------------------*/
yyerrlab1:
  yyerrstatus = 3;      /* Each real token shifted decrements this.  */

  /* Pop stack until we find a state that shifts the error token.  */
  for (;;)
    {
      yyn = yypact[yystate];
      if (!yypact_value_is_default (yyn))
        {
          yyn += YYSYMBOL_YYerror;
          if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYSYMBOL_YYerror)
            {
              yyn = yytable[yyn];
              if (0 < yyn)
                break;
            }
        }

      /* Pop the current state because it cannot handle the error token.  */
      if (yyssp == yyss)
        YYABORT;


      yydestruct ("Error: popping",
                  YY_ACCESSING_SYMBOL (yystate), yyvsp);
      YYPOPSTACK (1);
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END


  /* Shift the error token.  */
  YY_SYMBOL_PRINT ("Shifting", YY_ACCESSING_SYMBOL (yyn), yyvsp, yylsp);

  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturnlab;


/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturnlab;


/*-----------------------------------------------------------.
| yyexhaustedlab -- YYNOMEM (memory exhaustion) comes here.  |
`-----------------------------------------------------------*/
yyexhaustedlab:
  yyerror (YY_("memory exhausted"));
  yyresult = 2;
  goto yyreturnlab;


/*----------------------------------------------------------.
| yyreturnlab -- parsing is finished, clean up and return.  |
`----------------------------------------------------------*/
yyreturnlab:
  if (yychar != YYEMPTY)
    {
      /* Make sure we have latest lookahead translation.  See comments at
         user semantic actions for why this is necessary.  */
      yytoken = YYTRANSLATE (yychar);
      yydestruct ("Cleanup: discarding lookahead",
                  yytoken, &yylval);
    }
  /* Do not reclaim the symbols of the rule whose action triggered
     this YYABORT or YYACCEPT.  */
  YYPOPSTACK (yylen);
  YY_STACK_PRINT (yyss, yyssp);
  while (yyssp != yyss)
    {
      yydestruct ("Cleanup: popping",
                  YY_ACCESSING_SYMBOL (+*yyssp), yyvsp);
      YYPOPSTACK (1);
    }
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif

  return yyresult;
}

#line 785 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"


void
yyerror(const char *s)
{
	fprintf(stderr, "config: line %d: %s\n", yyline, s);
}

/*
 * return the passed string in a new space
 */
char *
ns(const char *str)
{
	register char *cp;

	cp = malloc((unsigned)(strlen(str)+1));
	(void) strcpy(cp, str);
	return (cp);
}

/*
 * add a device to the list of devices
 */
void
newdev(struct device *dp)
{
	register struct device *np;

	np = (struct device *) malloc(sizeof *np);
	*np = *dp;
	if (curp == 0)
		dtab = np;
	else
		curp->d_next = np;
	curp = np;
	curp->d_next = 0;
}

/*
 * note that a configuration should be made
 */
void
mkconf(char *sysname)
{
	register struct file_list *fl, **flp;

	fl = (struct file_list *) malloc(sizeof *fl);
	fl->f_type = SYSTEMSPEC;
	fl->f_needs = sysname;
	fl->f_rootdev = NODEV;
	fl->f_argdev = NODEV;
	fl->f_dumpdev = NODEV;
	fl->f_fn = 0;
	fl->f_next = 0;
	for (flp = confp; *flp; flp = &(*flp)->f_next)
		;
	*flp = fl;
	confp = flp;
}

struct file_list *
newswap(void)
{
	struct file_list *fl = (struct file_list *)malloc(sizeof (*fl));

	fl->f_type = SWAPSPEC;
	fl->f_next = 0;
	fl->f_swapdev = NODEV;
	fl->f_swapsize = 0;
	fl->f_needs = 0;
	fl->f_fn = 0;
	return (fl);
}

/*
 * Add a swap device to the system's configuration
 */
void
mkswap(struct file_list *syslist, struct file_list *fl, int size)
{
	register struct file_list **flp;

	if (syslist == 0 || syslist->f_type != SYSTEMSPEC) {
		yyerror("\"swap\" spec precedes \"config\" specification");
		return;
	}
	if (size < 0) {
		yyerror("illegal swap partition size");
		return;
	}
	/*
	 * Append swap description to the end of the list.
	 */
	flp = &syslist->f_next;
	for (; *flp && (*flp)->f_type == SWAPSPEC; flp = &(*flp)->f_next)
		;
	fl->f_next = *flp;
	*flp = fl;
	fl->f_swapsize = size;
	/*
	 * If first swap device for this system,
	 * set up f_fn field to insure swap
	 * files are created with unique names.
	 */
	if (syslist->f_fn)
		return;
	if (eq(fl->f_fn, "generic"))
		syslist->f_fn = ns(fl->f_fn);
	else
		syslist->f_fn = ns(syslist->f_needs);
}

/*
 * find the pointer to connect to the given device and number.
 * returns 0 if no such device and prints an error message
 */
struct device *
dconnect(const char *dev, int num)
{
	register struct device *dp;

	if (num == QUES)
		return (huhcon(dev));
	for (dp = dtab; dp != 0; dp = dp->d_next) {
		if ((num != dp->d_unit) || !eq(dev, dp->d_name))
			continue;
		if (dp->d_type != CONTROLLER && dp->d_type != MASTER) {
			(void) sprintf(errbuf,
			    "%s connected to non-controller", dev);
			yyerror(errbuf);
			return (0);
		}
		return (dp);
	}
	(void) sprintf(errbuf, "%s %d not defined", dev, num);
	yyerror(errbuf);
	return (0);
}

/*
 * connect to an unspecific thing
 */
struct device *
huhcon(const char *dev)
{
	register struct device *dp, *dcp;
	struct device rdev;	/* only used if dp is NULL */
	int oldtype;

	memset(&rdev, 0, sizeof rdev);

	/*
	 * First make certain that there are some of these to wildcard on
	 */
	for (dp = dtab; dp != 0; dp = dp->d_next)
		if (eq(dp->d_name, dev))
			break;
	if (dp == 0) {
		(void) sprintf(errbuf, "no %s's to wildcard", dev);
		yyerror(errbuf);
		return (0);
	}
	oldtype = dp->d_type;
	dcp = dp->d_conn;
	/*
	 * Now see if there is already a wildcard entry for this device
	 * (e.g. Search for a "uba ?")
	 */
	for (; dp != 0; dp = dp->d_next)
		if (eq(dev, dp->d_name) && dp->d_unit == -1)
			break;
	/*
	 * If there isn't, make one because everything needs to be connected
	 * to something.
	 */
	if (dp == 0) {
		dp = &rdev;
		init_dev(dp);
		dp->d_unit = QUES;
		dp->d_name = ns(dev);
		dp->d_type = oldtype;
		newdev(dp);
		dp = curp;
		/*
		 * Connect it to the same thing that other similar things are
		 * connected to, but make sure it is a wildcard unit
		 * (e.g. up connected to sc ?, here we make connect sc? to a
		 * uba?).  If other things like this are on the NEXUS or
		 * if they aren't connected to anything, then make the same
		 * connection, else call ourself to connect to another
		 * unspecific device.
		 */
		if (dcp == TO_NEXUS || dcp == 0)
			dp->d_conn = dcp;
		else
			dp->d_conn = dconnect(dcp->d_name, QUES);
	}
	return (dp);
}

void
init_dev(struct device *dp)
{

	dp->d_name = "OHNO!!!";
	dp->d_type = DEVICE;
	dp->d_conn = 0;
	dp->d_vec = 0;
	dp->d_addr = dp->d_pri = dp->d_flags = dp->d_dk = 0;
	dp->d_slave = dp->d_drive = dp->d_unit = UNKNOWN;
	if (machine == MACHINE_SUN2 || machine == MACHINE_SUN3
	    || machine == MACHINE_SUN4){
		dp->d_addr = UNKNOWN;
		dp->d_mach = dp->d_bus = 0;
	}
	if (machine == MACHINE_MIPSY || machine == MACHINE_MIPS){
		dp->d_addrmod = 0;
	}
	dp->d_init = 0;
}

/*
 * make certain that this is a reasonable type of thing to connect to a nexus
 */
void
check_nexus(struct device *dev, int num)
{

	switch (machine) {

	case MACHINE_VAX:
		if (!eq(dev->d_name, "uba") && !eq(dev->d_name, "mba"))
			yyerror("only uba's and mba's should be connected to the nexus");
		if (num != QUES)
			yyerror("can't give specific nexus numbers");
		break;

	case MACHINE_SUN:
		if (!eq(dev->d_name, "mb"))
			yyerror("only mb's should be connected to the nexus");
		break;

	case MACHINE_ROMP:
		if (!eq(dev->d_name, "iocc"))
			yyerror("only iocc's should be connected to the nexus");
		break;
        case MACHINE_SUN2:
		if (!eq(dev->d_name, "virtual") &&
		    !eq(dev->d_name, "obmem") &&
		    !eq(dev->d_name, "obio") &&
		    !eq(dev->d_name, "mbmem") &&
		    !eq(dev->d_name, "mbio") &&
		    !eq(dev->d_name, "vme16d16") &&
		    !eq(dev->d_name, "vme24d16")) {
			(void)sprintf(errbuf,
			    "unknown bus type `%s' for nexus connection on %s",
			    dev->d_name, machinename);
			yyerror(errbuf);
		}

	case MACHINE_MMAX:
		yyerror("don't grok 'nexus' on mmax -- try 'slot'.");
		break;
        case MACHINE_SUN3:
        case MACHINE_SUN4:
		if (!eq(dev->d_name, "virtual") &&
		    !eq(dev->d_name, "obmem") &&
		    !eq(dev->d_name, "obio") &&
		    !eq(dev->d_name, "mbmem") &&
		    !eq(dev->d_name, "mbio") &&
		    !eq(dev->d_name, "vme16d16") &&
		    !eq(dev->d_name, "vme24d16") &&
                    !eq(dev->d_name, "vme32d16") &&
		    !eq(dev->d_name, "vme16d32") &&
		    !eq(dev->d_name, "vme24d32") &&
		    !eq(dev->d_name, "vme32d32")) {
			(void)sprintf(errbuf,
			    "unknown bus type `%s' for nexus connection on %s",
			    dev->d_name, machinename);
			yyerror(errbuf);
		}
		break;
	case MACHINE_MIPSY:
	case MACHINE_MIPS:
		if (!eq(dev->d_name, "vme") && !eq(dev->d_name, "mbii"))
			yyerror("only vme's and mbii's should be connected to the nexus");
		if (num != QUES)
			yyerror("can't give specific nexus numbers");
		break;
	}
}

/*
 * make certain that this is a reasonable type of thing to connect to a slot
 */

void
check_slot(struct device *dev, int num)
{

	switch (machine) {

	case MACHINE_MMAX:
		if (!eq(dev->d_name, "emc"))
			yyerror("only emc's plug into backplane slots.");
		if (num == QUES)
			yyerror("specific slot numbers must be given");
		break;

	case MACHINE_SQT:
		if (!eq(dev->d_name, "mbad") &&
		    !eq(dev->d_name, "zdc") &&
		    !eq(dev->d_name, "sec")) {
			(void)sprintf(errbuf,
			    "unknown bus type `%s' for slot on %s",
			    dev->d_name, machinename);
			yyerror(errbuf);
		}
		break;

	default:
		yyerror("don't grok 'slot' for this machine -- try 'nexus'.");
		break;
	}
}

/*
 * Check system specification and apply defaulting
 * rules on root, argument, dump, and swap devices.
 */
void
checksystemspec(struct file_list *fl)
{
	char buf[BUFSIZ];
	register struct file_list *swap;
	int generic;

	if (fl == 0 || fl->f_type != SYSTEMSPEC) {
		yyerror("internal error, bad system specification");
		exit(1);
	}
	swap = fl->f_next;
	generic = swap && swap->f_type == SWAPSPEC && eq(swap->f_fn, "generic");
	if (fl->f_rootdev == NODEV && !generic) {
		yyerror("no root device specified");
		exit(1);
	}
	/*
	 * Default swap area to be in 'b' partition of root's
	 * device.  If root specified to be other than on 'a'
	 * partition, give warning, something probably amiss.
	 */
	if (swap == 0 || swap->f_type != SWAPSPEC) {
		dev_t dev;

		swap = newswap();
		dev = fl->f_rootdev;
		if (minor(dev) & DEV_MASK) {
			(void) sprintf(buf,
"Warning, swap defaulted to 'b' partition with root on '%c' partition",
				(minor(dev) & DEV_MASK) + 'a');
			yyerror(buf);
		}
		swap->f_swapdev =
		   makedev(major(dev), (minor(dev) &~ DEV_MASK) | ('b' - 'a'));
		swap->f_fn = devtoname(swap->f_swapdev);
		mkswap(fl, swap, 0);
	}
	/*
	 * Make sure a generic swap isn't specified, along with
	 * other stuff (user must really be confused).
	 */
	if (generic) {
		if (fl->f_rootdev != NODEV)
			yyerror("root device specified with generic swap");
		if (fl->f_argdev != NODEV)
			yyerror("arg device specified with generic swap");
		if (fl->f_dumpdev != NODEV)
			yyerror("dump device specified with generic swap");
		return;
	}
	/*
	 * Default argument device and check for oddball arrangements.
	 */
	if (fl->f_argdev == NODEV)
		fl->f_argdev = swap->f_swapdev;
	if (fl->f_argdev != swap->f_swapdev)
		yyerror("Warning, arg device different than primary swap");
	/*
	 * Default dump device and warn if place is not a
	 * swap area or the argument device partition.
	 */
	if (fl->f_dumpdev == NODEV)
		fl->f_dumpdev = swap->f_swapdev;
	if (fl->f_dumpdev != swap->f_swapdev && fl->f_dumpdev != fl->f_argdev) {
		struct file_list *p = swap->f_next;

		for (; p && p->f_type == SWAPSPEC; p = p->f_next)
			if (fl->f_dumpdev == p->f_swapdev)
				return;
		(void) sprintf(buf, "Warning, orphaned dump device, %s",
			"do you know what you're doing");
		yyerror(buf);
	}
}

/*
 * Verify all devices specified in the system specification
 * are present in the device specifications.
 */
void
verifysystemspecs(void)
{
	register struct file_list *fl;
	dev_t checked[50];
	register dev_t *pchecked = checked;

	for (fl = conf_list; fl; fl = fl->f_next) {
		if (fl->f_type != SYSTEMSPEC)
			continue;
		if (!finddev(fl->f_rootdev))
			deverror(fl->f_needs, "root");
		*pchecked++ = fl->f_rootdev;
		pchecked = verifyswap(fl->f_next, checked, pchecked);
#define	samedev(dev1, dev2) \
	((minor(dev1) &~ DEV_MASK) != (minor(dev2) &~ DEV_MASK))
		if (!alreadychecked(fl->f_dumpdev, checked, pchecked)) {
			if (!finddev(fl->f_dumpdev))
				deverror(fl->f_needs, "dump");
			*pchecked++ = fl->f_dumpdev;
		}
		if (!alreadychecked(fl->f_argdev, checked, pchecked)) {
			if (!finddev(fl->f_argdev))
				deverror(fl->f_needs, "arg");
			*pchecked++ = fl->f_argdev;
		}
	}
}

/*
 * Do as above, but for swap devices.
 */
dev_t *
verifyswap(struct file_list *fl, dev_t checked[], dev_t *pchecked)
{

	for (;fl && fl->f_type == SWAPSPEC; fl = fl->f_next) {
		if (eq(fl->f_fn, "generic"))
			continue;
		if (alreadychecked(fl->f_swapdev, checked, pchecked))
			continue;
		if (!finddev(fl->f_swapdev))
			fprintf(stderr,
			   "config: swap device %s not configured", fl->f_fn);
		*pchecked++ = fl->f_swapdev;
	}
	return (pchecked);
}

/*
 * Has a device already been checked
 * for it's existence in the configuration?
 */
int
alreadychecked(dev_t dev, dev_t list[], dev_t *last)
{
	register dev_t *p;

	for (p = list; p < last; p++)
		if (samedev(*p, dev))
			return (1);
	return (0);
}

void
deverror(const char *systemname, const char *devtype)
{

	fprintf(stderr, "config: %s: %s device not configured\n",
		systemname, devtype);
}

/*
 * Look for the device in the list of
 * configured hardware devices.  Must
 * take into account stuff wildcarded.
 */
/*ARGSUSED*/
int
finddev(dev_t dev)
{

	/* punt on this right now */
	return (1);
}
