/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison interface for Yacc-like parsers in C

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

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

#ifndef YY_YY_PARSER_H_INCLUDED
# define YY_YY_PARSER_H_INCLUDED
/* Debug traces.  */
#ifndef YYDEBUG
# define YYDEBUG 0
#endif
#if YYDEBUG
extern int yydebug;
#endif

/* Token kinds.  */
#ifndef YYTOKENTYPE
# define YYTOKENTYPE
  enum yytokentype
  {
    YYEMPTY = -2,
    YYEOF = 0,                     /* "end of file"  */
    YYerror = 256,                 /* error  */
    YYUNDEF = 257,                 /* "invalid token"  */
    ADDRMOD = 258,                 /* ADDRMOD  */
    AND = 259,                     /* AND  */
    ANY = 260,                     /* ANY  */
    ARGS = 261,                    /* ARGS  */
    AT = 262,                      /* AT  */
    BIN = 263,                     /* BIN  */
    BUILDDIR = 264,                /* BUILDDIR  */
    COMMA = 265,                   /* COMMA  */
    CONFIG = 266,                  /* CONFIG  */
    CONFIGDIR = 267,               /* CONFIGDIR  */
    CONTROLLER = 268,              /* CONTROLLER  */
    CPU = 269,                     /* CPU  */
    CSR = 270,                     /* CSR  */
    DEVICE = 271,                  /* DEVICE  */
    DISK = 272,                    /* DISK  */
    DRIVE = 273,                   /* DRIVE  */
    DST = 274,                     /* DST  */
    DUMPS = 275,                   /* DUMPS  */
    EQUALS = 276,                  /* EQUALS  */
    FLAGS = 277,                   /* FLAGS  */
    IDENT = 278,                   /* IDENT  */
    INIT = 279,                    /* INIT  */
    MACHINE = 280,                 /* MACHINE  */
    MAJOR = 281,                   /* MAJOR  */
    MASTER = 282,                  /* MASTER  */
    MAXUSERS = 283,                /* MAXUSERS  */
    MAXDSIZ = 284,                 /* MAXDSIZ  */
    MBA = 285,                     /* MBA  */
    MBII = 286,                    /* MBII  */
    MINOR = 287,                   /* MINOR  */
    MINUS = 288,                   /* MINUS  */
    NEXUS = 289,                   /* NEXUS  */
    OBJECTDIR = 290,               /* OBJECTDIR  */
    ON = 291,                      /* ON  */
    OPTIONS = 292,                 /* OPTIONS  */
    MAKEOPTIONS = 293,             /* MAKEOPTIONS  */
    PRIORITY = 294,                /* PRIORITY  */
    PROFILE = 295,                 /* PROFILE  */
    PSEUDO_DEVICE = 296,           /* PSEUDO_DEVICE  */
    ROOT = 297,                    /* ROOT  */
    SEMICOLON = 298,               /* SEMICOLON  */
    SIZE = 299,                    /* SIZE  */
    SLAVE = 300,                   /* SLAVE  */
    SOURCEDIR = 301,               /* SOURCEDIR  */
    SWAP = 302,                    /* SWAP  */
    TIMEZONE = 303,                /* TIMEZONE  */
    TRACE = 304,                   /* TRACE  */
    UBA = 305,                     /* UBA  */
    VECTOR = 306,                  /* VECTOR  */
    VME = 307,                     /* VME  */
    VME16D16 = 308,                /* VME16D16  */
    VME24D16 = 309,                /* VME24D16  */
    VME32D16 = 310,                /* VME32D16  */
    VME16D32 = 311,                /* VME16D32  */
    VME24D32 = 312,                /* VME24D32  */
    VME32D32 = 313,                /* VME32D32  */
    LUN = 314,                     /* LUN  */
    SLOT = 315,                    /* SLOT  */
    TAPE = 316,                    /* TAPE  */
    ID = 317,                      /* ID  */
    NUMBER = 318,                  /* NUMBER  */
    FPNUMBER = 319                 /* FPNUMBER  */
  };
  typedef enum yytokentype yytoken_kind_t;
#endif
/* Token kinds.  */
#define YYEMPTY -2
#define YYEOF 0
#define YYerror 256
#define YYUNDEF 257
#define ADDRMOD 258
#define AND 259
#define ANY 260
#define ARGS 261
#define AT 262
#define BIN 263
#define BUILDDIR 264
#define COMMA 265
#define CONFIG 266
#define CONFIGDIR 267
#define CONTROLLER 268
#define CPU 269
#define CSR 270
#define DEVICE 271
#define DISK 272
#define DRIVE 273
#define DST 274
#define DUMPS 275
#define EQUALS 276
#define FLAGS 277
#define IDENT 278
#define INIT 279
#define MACHINE 280
#define MAJOR 281
#define MASTER 282
#define MAXUSERS 283
#define MAXDSIZ 284
#define MBA 285
#define MBII 286
#define MINOR 287
#define MINUS 288
#define NEXUS 289
#define OBJECTDIR 290
#define ON 291
#define OPTIONS 292
#define MAKEOPTIONS 293
#define PRIORITY 294
#define PROFILE 295
#define PSEUDO_DEVICE 296
#define ROOT 297
#define SEMICOLON 298
#define SIZE 299
#define SLAVE 300
#define SOURCEDIR 301
#define SWAP 302
#define TIMEZONE 303
#define TRACE 304
#define UBA 305
#define VECTOR 306
#define VME 307
#define VME16D16 308
#define VME24D16 309
#define VME32D16 310
#define VME16D32 311
#define VME24D32 312
#define VME32D32 313
#define LUN 314
#define SLOT 315
#define TAPE 316
#define ID 317
#define NUMBER 318
#define FPNUMBER 319

/* Value type.  */
#if ! defined YYSTYPE && ! defined YYSTYPE_IS_DECLARED
union YYSTYPE
{
#line 30 "/home/zzy/xnu_backup/xnu-S2I9100/xnu//SETUP//config/parser.y"

	char	*str;
	int	val;
	struct	file_list *file;
	struct	idlst *lst;

#line 202 "parser.h"

};
typedef union YYSTYPE YYSTYPE;
# define YYSTYPE_IS_TRIVIAL 1
# define YYSTYPE_IS_DECLARED 1
#endif


extern YYSTYPE yylval;


int yyparse (void);


#endif /* !YY_YY_PARSER_H_INCLUDED  */
