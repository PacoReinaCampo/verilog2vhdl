////////////////////////////////////////////////////////////////////////////////
//                                            __ _      _     _               //
//                                           / _(_)    | |   | |              //
//                __ _ _   _  ___  ___ _ __ | |_ _  ___| | __| |              //
//               / _` | | | |/ _ \/ _ \ '_ \|  _| |/ _ \ |/ _` |              //
//              | (_| | |_| |  __/  __/ | | | | | |  __/ | (_| |              //
//               \__, |\__,_|\___|\___|_| |_|_| |_|\___|_|\__,_|              //
//                  | |                                                       //
//                  |_|                                                       //
//                                                                            //
//                                                                            //
//              Verilog to VHDL                                               //
//              HDL Translator                                                //
//                                                                            //
////////////////////////////////////////////////////////////////////////////////

/* Copyright (c) 2016-2017 by the author(s)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * =============================================================================
 * Author(s):
 *   Francisco Javier Reina Campo <pacoreinacampo@queenfield.tech>
 */

#include "verilog2vhdl.h"

#include <errno.h>
#include <limits.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>

#define max(x, y) (((x) > (y)) ? (x) : (y))
#define topchar(s) (*(s))
#define lastchar(s) (*(s + (strlen(s) - 1)))

static int SysidA;
static Boolean HasPackages;
static TCELLPNT ModuleBody, ModulePorts, ModuleGenerics, PackageOwner;
static int PackageDepth;
int SysidC;
int SysidJ;
int SysidG;
int SysidP;
TCELLPNT ParseTreeTop;
Boolean ParseError;
SIGLIST *SigListTop;
COMMENTLIST *CommentListTop;
COMPONENTLIST *ComponentListTop;
LINELIST *LineListTop;

TCELLPNT range_parameter = NULLCELL;

//////////////////////////////////////////////////////////////////////
// Memory allocation/free
//////////////////////////////////////////////////////////////////////

////////////////// TREECELL type (parse tree NODE) ///////////////////

// malloc NODE
// parameter:
// typ:     Type of token
// str:     ID or number value (if exists)
// linenum: HDL line number
// return: Node cell
TCELLPNT MallocTcell(int typ, char *str, int linenum) {
  register TCELLPNT retval;
  if ((retval = (TCELLPNT)malloc(sizeof(TREECELL))) == NULLCELL) {
    fprintf(stderr, "INTERNAL ERROR: malloc failure in MallocTcell()\n");
    return (NULLCELL);
  }

  CellLine(retval) = linenum;
  CellType(retval) = typ;
  if (str == NULLSTR)
    CellStr(retval) = NULLSTR;
  else {
    if ((CellStr(retval) = (char *)malloc(strlen(str) + 1)) == NULLSTR) {
      fprintf(stderr, "INTERNAL ERROR: malloc failure in MallocTcell()\n");
      free(retval);
      return (NULLCELL);
    } else
      strcpy(CellStr(retval), str);
  }

  SetNext(retval, NULLCELL);
  SetInfo0(retval, NULLCELL);
  SetInfo1(retval, NULLCELL);
  SetInfo2(retval, NULLCELL);
  SetInfo3(retval, NULLCELL);
  SetInfo4(retval, NULLCELL);
  SetInfo5(retval, NULLCELL);
  SetSig(retval, NULLSIG);
  SetCmp(retval, NULLCMP);

  return (retval);
}

// Copy NODE
// parameter:
// src:    node cell
// return: copy of the cell (NOTE: signal list and component list are
// NOT copied)
TCELLPNT CopyTcell(TCELLPNT src) {
  register TCELLPNT retval;
  if (src == NULLCELL)
    return (NULLCELL);

  if ((retval = (TCELLPNT)malloc(sizeof(TREECELL))) == NULLCELL) {
    fprintf(stderr, "INTERNAL ERROR: malloc failure in CopyTcell()\n");
    return (NULLCELL);
  }

  CellLine(retval) = CellLine(src);
  CellType(retval) = CellType(src);

  if (CellStr(src) == NULLSTR)
    CellStr(retval) = NULLSTR;
  else {
    if ((CellStr(retval) = (char *)malloc(strlen(CellStr(src)) + 1)) ==
        NULLSTR) {
      fprintf(stderr, "INTERNAL ERROR: malloc failure in CopyTcell()\n");
      free(retval);
      return (NULLCELL);
    } else
      strcpy(CellStr(retval), CellStr(src));
  }

  NextCell(retval) = NextCell(src);
  CellInfo0(retval) = CellInfo0(src);
  CellInfo1(retval) = CellInfo1(src);
  CellInfo2(retval) = CellInfo2(src);
  CellInfo3(retval) = CellInfo3(src);
  CellInfo4(retval) = CellInfo4(src);
  CellInfo5(retval) = CellInfo5(src);

  SetSig(retval, NULLSIG);
  SetCmp(retval, NULLCMP);

  return (retval);
}

// Copy parse tree
// parameter:
// src: node cell
// return: copy of the tree (NOTE: signal list and component list are
// NOT copied)
TCELLPNT CopyTree(TCELLPNT src) {
  register TCELLPNT retval;
  if (src == NULLCELL)
    return (NULLCELL);

  retval = CopyTcell(src);
  if (retval != NULLCELL) {
    CellInfo0(retval) = CopyTree(CellInfo0(src));
    CellInfo1(retval) = CopyTree(CellInfo1(src));
    CellInfo2(retval) = CopyTree(CellInfo2(src));
    CellInfo3(retval) = CopyTree(CellInfo3(src));
    CellInfo4(retval) = CopyTree(CellInfo4(src));
    CellInfo5(retval) = CopyTree(CellInfo5(src));
  }
  return (retval);
}

// free NODE
// parameter:
// cell: node cell
void FreeTcell(TCELLPNT cell) {
  if (cell == NULLCELL)
    return;

  if (CellStr(cell) != NULLSTR)
    free(CellStr(cell));
  FreeSigList(CellSig(cell));
  FreeComponentList(CellCmp(cell));
  free(cell);
}

// free parse-tree
// parameter:
// top: top of parse tree
void FreeTree(TCELLPNT top) {
  if (top == NULLCELL)
    return;

  FreeTree(CellInfo0(top));
  FreeTree(CellInfo1(top));
  FreeTree(CellInfo2(top));
  FreeTree(CellInfo3(top));
  FreeTree(CellInfo4(top));
  FreeTree(CellInfo5(top));

  FreeTcell(top);
}

///////////////////////// SIGLIST type /////////////////////////

// make new signal list
// return: Top of signal list
SIGLIST *MakeNewSigList(void) {
  register SIGLIST *retval = (SIGLIST *)malloc(sizeof(SIGLIST));
  if (retval != NULLSIG) {
    NextSig(retval) = NULLSIG;
    SigStr(retval) = NULLSTR;
  }
  return (retval);
}

// free signal list
// parameter:
// top: top of signal list
void FreeSigList(SIGLIST *top) {
  register SIGLIST *ptr, *nextptr;
  if (top == NULLSIG)
    return;
  for (ptr = top; ptr != NULLSIG; ptr = nextptr) {
    nextptr = NextSig(ptr);
    if (SigStr(ptr) != NULLSTR)
      free(SigStr(ptr));
    free(ptr);
  }
}

// append new signal name to signal list
// parameter:
// top:    Top of signal list
// inpsig: Parse tree of signal declaration
//(T_INPUT/T_OUTPUT/T_INOUT/T_REG/T_WIRE)
// issig:  True if the signal type is internal wire/reg
// isinp:  True if the signal direction is input
// isout:  True if the signal direction is output
// return: False if a signal with the same name is already in signal list
Boolean RegisterSignal(SIGLIST *top, TCELLPNT inpsig, Boolean issig,
                       Boolean isinp, Boolean isout) {
  register TCELLPNT inpptr;
  register SIGLIST *listptr;

  if (top == (SIGLIST *)NULL || inpsig == NULLCELL)
    return (False);

  for (inpptr = CellInfo1(inpsig); inpptr != NULLCELL;
       inpptr = NextCell(inpptr)) { // for each signal (signame_list)
    register TCELLPNT signal;
    signal = CellInfo0(inpptr); // (signame, N_SIGNAL/N_SIGNAL_WIDTH)

    for (listptr = top; NextSig(listptr) != (SIGLIST *)NULL;
         listptr = NextSig(listptr)) {
      #ifdef UNIX
      if (!strcasecmp(CellStr(signal), SigStr(listptr))) {
      #endif
        #ifdef WINDOWS
        if (!stricmp(CellStr(signal), SigStr(listptr))) {
        #endif
          // same signal is found.
          // check if the one is I/O port and another is internal wire/reg
          // (if so, it is not an error)
          if ((SigIsOut(listptr) == True && CellType(inpsig) == T_REG) ||
              (SigIsOut(listptr) == True && CellType(inpsig) == T_WIRE) ||
              (SigIsSig(listptr) == True && CellType(inpsig) == T_OUTPUT)) {
            SigIsOut(listptr) = True;
            SigIsSig(listptr) = True;
            return (True);
          }

          if ((SigIsInp(listptr) == True && CellType(inpsig) == T_WIRE) ||
              (SigIsSig(listptr) == True && CellType(inpsig) == T_INPUT)) {
            SigIsInp(listptr) = True;
            SigIsSig(listptr) = True;
            return (True);
          }

          if (SigIsSig(listptr) == True && CellType(inpsig) == T_INOUT) {
            SigIsInp(listptr) = True;
            SigIsOut(listptr) = True;
            SigIsSig(listptr) = True;
            return (True);
          }

          return (False); // duplicate signal declarations
        }
      }

      if ((SigStr(listptr) = (char *)malloc(strlen(CellStr(signal)) + 1)) ==
          (char *)NULL)
        return (False);
      strcpy(SigStr(listptr), CellStr(signal));

      SigType(listptr) = inpsig;
      SigIsSig(listptr) = issig;
      SigIsInp(listptr) = isinp;
      SigIsOut(listptr) = isout;
      SigRefer(listptr) = False;

      NextSig(listptr) = MakeNewSigList();
    }

    return (True);
  }

  // search a signal in signal list
  // parameter:
  // top:    Top of signal list
  // name:   Signal name
  // return: If the given signal name is registered in the list, pointer to
  // signal list cell.  Otherwise NULL.
  SIGLIST *SearchSignal(SIGLIST * top, char *name) {
    register SIGLIST *ptr;
    if (top == (SIGLIST *)NULL || name == NULLSTR)
      return ((SIGLIST *)NULL);

    for (ptr = top; NextSig(ptr) != (SIGLIST *)NULL; ptr = NextSig(ptr)) {
      if (!strcmp(name, SigStr(ptr)))
        return (ptr);
    }
    return ((SIGLIST *)NULL);
  }

  // check if a signal name corresponds to I/O port
  // parameter:
  // top:    Top of signal list
  // name:   Signal name
  // return: True, if the given signal name corresponds to I/O port
  Boolean IsInOut(SIGLIST * top, char *name) {
    register SIGLIST *ptr;
    if (top == (SIGLIST *)NULL || name == NULLSTR)
      return (False);

    for (ptr = top; NextSig(ptr) != (SIGLIST *)NULL; ptr = NextSig(ptr)) {
      if (!strcmp(name, SigStr(ptr))) {
        if (SigIsOut(ptr) == True || SigIsInp(ptr) == True)
          return (True);
        return (False);
      }
    }
    return (False);
  }

  // check number of internal wire/reg
  // parameter:
  // top:    Top of parse tree of signal declarations
  // signal: Top of signal list
  // return: number of internal wire/reg
  int ChkValidSigDefNum(TCELLPNT top, SIGLIST * signal) {
    TCELLPNT ptr;
    int retval;
    if (top == NULLCELL || signal == NULLSIG)
      return (0);
    if (CellType(top) != N_EXPRESSION_LIST)
      return (0);
    for (ptr = top, retval = 0; ptr != NULLCELL; ptr = NextCell(ptr)) {
      if (CellType(CellInfo0(ptr)) != N_SIGNAL)
        continue;
      if (IsInOut(signal, CellStr(CellInfo0(ptr))) == True)
        continue;
      retval++;
    }
    return (retval);
  }

  ///////////////////////// COMPONENTLIST type /////////////////////////

  // make new component list
  // return: top of comment list
  COMPONENTLIST *MakeNewComponentList(void) {
    register COMPONENTLIST *retval;
    retval = (COMPONENTLIST *)malloc(sizeof(COMPONENTLIST));
    if (retval != NULLCMP) {
      NextCmp(retval) = NULLCMP;
      CmpStr(retval) = NULLSTR;
    }
    return (retval);
  }

  // free component list
  // parameter:
  // top: top of component list
  void FreeComponentList(COMPONENTLIST * top) {
    register COMPONENTLIST *ptr, *nextptr;
    if (top == NULLCMP)
      return;
    for (ptr = top; ptr != NULLCMP; ptr = nextptr) {
      nextptr = NextCmp(ptr);
      if (CmpStr(ptr) != NULLSTR)
        free(CmpStr(ptr));
      free(ptr);
    }
  }

  // append new component to component list
  // parameter:
  // top: top of component list
  // map: top of parse tree of component declaration
  void RegisterComponent(COMPONENTLIST * top, TCELLPNT map) {
    register COMPONENTLIST *ptr;
    if (top == NULLCMP || map == NULLCELL)
      return;

    for (ptr = top; NextCmp(ptr) != NULLCMP; ptr = NextCmp(ptr)) {
      if (!strcmp(CmpStr(ptr), CellStr(CellInfo0(map))))
        return; // already exist
    }

    if ((CmpStr(ptr) = (char *)malloc(strlen(CellStr(CellInfo0(map))) + 1)) ==
        (char *)NULL)
      return;
    strcpy(CmpStr(ptr), CellStr(CellInfo0(map)));
    CmpTree(ptr) = map;
    NextCmp(ptr) = MakeNewComponentList();
  }

  ///////////////////////// COMMENTLIST type /////////////////////////

  // make new comment list
  // return: top of comment list
  COMMENTLIST *MakeNewCommentList(void) {
    register COMMENTLIST *retval;
    retval = (COMMENTLIST *)malloc(sizeof(COMMENTLIST));
    if (retval != (COMMENTLIST *)NULL) {
      NextComment(retval) = (COMMENTLIST *)NULL;
      CommentStr(retval) = NULLSTR;
    } else {
      fprintf(stderr,
              "INTERNAL ERROR: malloc failure in MakeNewCommentList()\n");
    }
    return (retval);
  }

  // free comment list
  // parameter:
  // top: top of comment list
  void FreeCommentList(COMMENTLIST * top) {
    register COMMENTLIST *ptr, *nextptr;
    if (top == (COMMENTLIST *)NULL)
      return;
    for (ptr = top; ptr != (COMMENTLIST *)NULL; ptr = nextptr) {
      nextptr = NextComment(ptr);
      if (CommentStr(ptr) != NULLSTR)
        free(CommentStr(ptr));
      free(ptr);
    }
  }

  // append new comment to comment list
  // parameter:
  // top:     top of comment list
  // str:     comment
  // linenum: HDL line number (NOTE: pointer to int value)
  void RegisterComment(COMMENTLIST * top, char *str, int *linenum) {
    register COMMENTLIST *ptr;
    char *buf, *dest;
    const char *src;
    Boolean block = (*str == '/' && str[1] == '*') ? True : False;
    size_t length = strlen(str);

    if (top == (COMMENTLIST *)NULL)
      return;

    // set pointer to the last of the comment list
    for (ptr = top; NextComment(ptr) != (COMMENTLIST *)NULL;
         ptr = NextComment(ptr))
      ;

    CommentLine(ptr) = *linenum;
    buf = (char *)malloc(length * 3 + 2);
    if (buf == NULLSTR) {
      fprintf(stderr, "INTERNAL ERROR: malloc failure in RegisterComment()\n");
      exit(EXIT_FAILURE);
    }

    src = str;
    dest = buf;
    if (*src == '/') {
      *dest++ = '-';
      *dest++ = '-';
      src += 2;
    }

    while (*src != '\0') {
      if (block == True && *src == '*' && src[1] == '/') {
        src += 2;
        block = False;
        continue;
      }
      if (*src == '\r') {
        src++;
        continue;
      }
      if ((*dest++ = *src++) == '\n') {
        (*linenum)++;
        if (block == True) {
          *dest++ = '-';
          *dest++ = '-';
        }
      }
    }
    if (dest != buf && dest[-1] != '\n')
      *dest++ = '\n';
    *dest = '\0';
    CommentStr(ptr) = buf;

    CommentPrn(ptr) = False;
    NextComment(ptr) = MakeNewCommentList();
  }

  //////////////////////////////////////////////////////////////////////
  // Parse-tree modification functions
  //////////////////////////////////////////////////////////////////////

  // convert "signal <= condition ? expression : expression" to an IF statement,
  // if it is in an always statement.
  // (to: if condition then signal <= expression else signal <=
  //expression)
  // parameter:
  // top:       top of parse tree of expr (T_SELECT)
  // substtype: signal substitution ('<=', N_NET_ASSIGN) or variable
  //substitution (':=', N_VARIABLE_ASSIGN)
  // lval:      L value of substitution
  void ConvertCondexp2If(TCELLPNT top, int substtype, TCELLPNT lval) {
    if (top == NULLCELL)
      return;

    switch (CellType(top)) {
    case T_SELECT:
      CellType(top) = T_IF;
      ConvertCondexp2If(CellInfo1(top), substtype, lval); // then
      ConvertCondexp2If(CellInfo2(top), substtype, lval); // else
      break;

    case N_PARENTESIS:
    case N_DUMMY:
      ConvertCondexp2If(CellInfo0(top), substtype, lval);
      break;

    default: {
      register TCELLPNT rval;
      rval = CopyTcell(top);
      CellType(top) = substtype;       // N_NET_ASSIGN/N_VARIABLE_ASSIGN
      CellInfo0(top) = CopyTree(lval); // signal
      CellInfo1(top) = rval;
    } break;
    }
  }

  // remove excess parentheses by replacing dummy nodes (for 'when' statement)
  // parameter:
  // top: top of parse tree of expr (T_SELECT)
  void ConvertParen2Dummy(TCELLPNT top) {
    if (top == NULLCELL)
      return;

    switch (CellType(top)) {
    case T_SELECT:
      ConvertParen2Dummy(CellInfo1(top)); // then
      ConvertParen2Dummy(CellInfo2(top)); // else
      break;

    case N_PARENTESIS:
      if (CellType(CellInfo0(top)) == N_PARENTESIS ||
          CellType(CellInfo0(top)) == T_SELECT) {
        CellType(top) = N_DUMMY;
      }
      ConvertParen2Dummy(CellInfo0(top));
      break;

    case N_DUMMY:
      ConvertParen2Dummy(CellInfo0(top));
      break;

    default:
      break;
    }
  }

  // check if a given signal is referred in an IF statement or not (for
  // analyzing 'always' statement)
  // parameter:
  // top:    top of parse tree of IF statement
  // signal: signal node (T_ID/N_SIGNAL/N_SIGNAL_WIDTH)
  // return: True if the signal is referred
  Boolean UsedSignalinIfCond(TCELLPNT top, TCELLPNT signal) {
    if (top == NULLCELL || signal == NULLCELL)
      return (False);

    switch (CellType(top)) {
    case T_IF:
      if (UsedSignalinIfCond(CellInfo0(top), signal) == True) // condition
        return (True);
      if (UsedSignalinIfCond(CellInfo1(top), signal) == True) // then
        return (True);
      if (UsedSignalinIfCond(CellInfo2(top), signal) == True) // else
        return (True);
      return (False);
    case N_EXPRESSION_DOT_LIST:
      return (UsedSignalinIfCond(CellInfo0(top), CellInfo0(signal)));

    case T_AND:
    case T_NAND:
    case T_OR:
    case T_NOR:
    case T_XOR:
    case T_XNOR:
    case T_LOGIC_AND:
    case T_LOGIC_OR:
    case T_LOGIC_EQ:
    case T_LOGIC_NEQ:
      if (UsedSignalinIfCond(CellInfo0(top), signal) == True) // left
        return (True);
      if (UsedSignalinIfCond(CellInfo1(top), signal) == True) // right
        return (True);
      return (False);

    case N_PARENTESIS:
    case N_DUMMY:
    case N_UPLUS:
    case N_UMINUS:
    case T_NOT:
    case T_LOGIC_NOT:
      return (UsedSignalinIfCond(CellInfo0(top), signal));

    case T_ID:
    case T_SENTENCE:
    case N_SIGNAL:
    case N_SIGNAL_WIDTH:
      if (!strcmp(CellStr(top), CellStr(signal)))
        return (True);
      return (False);

    default:
      break;
    }
    return (False);
  }

  // replace node type from N_EXPRESSION_LIST into N_SIGNAL_LIST (used in
  // portmap part)
  // parameter:
  // top: top of parse tree (N_EXPRESSION_LIST)
  void ConvertExplist2Substlist(TCELLPNT top) {
    register TCELLPNT ptr;
    if (top == NULLCELL)
      return;
    for (ptr = top; ptr != NULLCELL; ptr = NextCell(ptr)) {
      if (CellType(ptr) == N_EXPRESSION_LIST)
        CellType(ptr) = N_SIGNAL_LIST;
    }
  }

  //////////////////////////////////////////////////////////////////////
  // evaluate expressions and etc
  //////////////////////////////////////////////////////////////////////

  // Read an unsigned decimal integer, ignoring Verilog digit separators.
  static Boolean readDecimal(const char *start, const char *end, int *result) {
    int value = 0;
    Boolean hasdigit = False;

    for (; start != end; start++) {
      if (*start == '_')
        continue;
      if (*start < '0' || *start > '9' || value > (INT_MAX - (*start - '0')) / 10)
        return (False);
      value = value * 10 + (*start - '0');
      hasdigit = True;
    }
    if (hasdigit == True)
      *result = value;
    return (hasdigit);
  }

  // Return the declared width of a sized literal.
  static int literalWidth(const char *str) {
    const char *quote = strchr(str, '\'');
    int width;

    if (quote == NULLSTR || readDecimal(str, quote, &width) == False || width == 0)
      return (-1);
    return (width);
  }

  // evaluate signal-width of expression
  // parameter:
  // top:    Top of parse tree of expression
  // return: width, if it was determined.  Otherwise, -1.
  int EvalExpWidth(TCELLPNT top) {
    int lval, rval;
    if (top == NULLCELL)
      return (-1);
    switch (CellType(top)) {
    case N_DUMMY:
    case N_PARENTESIS:
    case N_UPLUS:
    case N_UMINUS:
    case T_NOT: /* T_NOT */
      return (EvalExpWidth(CellInfo0(top)));

    case T_LOGIC_NOT:      /* T_LOGIC_NOT */
    case T_LOGIC_OR:       /* T_LOGIC_OR */
    case T_LOGIC_AND:      /* T_LOGIC_AND */
    case T_LOGIC_EQ:       /* T_LOGIC_EQ */
    case T_LOGIC_NEQ:      /* T_LOGIC_NEQ */
    case T_GE:             /* T_GE */
    case T_LE:             /* T_LE */
    case T_GT:             /* T_GT */
    case T_LS:             /* T_LS */
    case N_REDUCTION_AND:  /* N_REDUCTION_AND info0=expression */
    case N_REDUCTION_OR:   /* N_REDUCTION_OR info0=expression */
    case N_REDUCTION_XOR:  /* N_REDUCTION_XOR info0=expression */
    case N_REDUCTION_NAND: /* N_REDUCTION_NAND info0=expression */
    case N_REDUCTION_NOR:  /* N_REDUCTION_NOR info0=expression */
    case N_REDUCTION_XNOR: /* N_REDUCTION_XNOR info0=expression */
      return (1);

    case T_OR:    /* T_OR */
    case T_NOR:   /* T_NOR */
    case T_AND:   /* T_AND */
    case T_NAND:  /* T_NAND */
    case T_XOR:   /* T_XOR */
    case T_XNOR:  /* T_XNOR */
    case T_PLUS:  /* T_PLUS */
    case T_MINUS: /* T_MINUS */
      lval = EvalExpWidth(CellInfo0(top));
      rval = EvalExpWidth(CellInfo1(top));
      if (lval < 0 && rval < 0)
        return (-1);
      else if (rval < 0)
        return (lval);
      else if (lval < 0)
        return (rval);
      else if (rval == lval)
        return (rval);
      else { // rval != lval
        fprintf(stderr, "signal width difference\n");
        return (max(lval, rval));
      }
      break;

    case T_RSHIFT:                           /* T_RSHIFT */
    case T_LSHIFT:                           /* T_LSHIFT */
      return (EvalExpWidth(CellInfo0(top))); // == L width

    case T_BINDIGIT: /* T_BINDIGIT */
    case T_OCTDIGIT: /* T_OCTDIGIT */
    case T_DECDIGIT: /* T_DECDIGIT */
    case T_HEXDIGIT: /* T_HEXDIGIT */
      return (32);

    case T_WIDTH_BINDIGIT: /* T_WIDTH_BINDIGIT */
    case T_WIDTH_OCTDIGIT: /* T_WIDTH_OCTDIGIT */
    case T_WIDTH_DECDIGIT: /* T_WIDTH_DECDIGIT */
    case T_WIDTH_HEXDIGIT: /* T_WIDTH_HEXDIGIT */
      return (literalWidth(CellStr(top)));

    case T_PARAMETER_BINDIGIT: /* T_PARAMETER_BINDIGIT */
    case T_PARAMETER_OCTDIGIT: /* T_PARAMETER_OCTDIGIT */
    case T_PARAMETER_DECDIGIT: /* T_PARAMETER_DECDIGIT */
    case T_PARAMETER_HEXDIGIT: /* T_PARAMETER_HEXDIGIT */
      break;

    case T_GENERIC_BINDIGIT: /* T_GENERIC_BINDIGIT */
    case T_GENERIC_OCTDIGIT: /* T_GENERIC_OCTDIGIT */
    case T_GENERIC_DECDIGIT: /* T_GENERIC_DECDIGIT */
    case T_GENERIC_HEXDIGIT: /* T_GENERIC_HEXDIGIT */
      break;

    case N_COPY_SIGNAL: /* N_COPY_SIGNAL info0=copy times, info1=expr */
      if (EvalExpValue(CellInfo0(top), &lval) == False)
        return (-1);
      if ((rval = EvalExpWidth(CellInfo1(top))) < 0 || lval < 0 ||
          __builtin_mul_overflow(lval, rval, &lval))
        return (-1);
      return (lval);

    case N_CONCATENATION: /* N_CONCATENATION info0=list */
    {
      // check expression-list
      register TCELLPNT ptr;
      int retval, val;
      for (ptr = CellInfo0(top), retval = 0; ptr != NULLCELL;
           ptr = NextCell(ptr)) {
        if ((val = EvalExpWidth(CellInfo0(ptr))) < 0 ||
            __builtin_add_overflow(retval, val, &retval))
          return (-1);
      }
      return (retval);
    }

    case T_DIV:           /* T_DIV */
    case T_EXP:           /* T_EXP */
    case T_MOD:           /* T_MOD */
    case T_MULT:          /* T_MULT */
    case T_NATDIGIT:      /* T_NATDIGIT */
    case N_FUNCTION_CALL: /* N_FUNCTION_CALL info0=list */
    case N_SIGNAL_WIDTH:  /* N_SIGNAL_WIDTH info0=width */
    case T_ID:
    case T_SENTENCE:
    case N_SIGNAL: /* N_SIGNAL */
    default:
      break;
    }
    return (-1);
  }

  // evaluate integer value
  // parameter:
  // top:    Top of parse tree
  // ret:    Pointer to result variable
  // return: True if evaluating value is successful without overflow.
  Boolean EvalExpValue(TCELLPNT top, int *ret) {
    int lval, rval, result;
    if (top == NULLCELL)
      return (False);

    switch (CellType(top)) {
    case N_DUMMY:
    case N_PARENTESIS:
    case N_UPLUS:
      return (EvalExpValue(CellInfo0(top), ret));

    case N_UMINUS:
      if (EvalExpValue(CellInfo0(top), &lval) == False ||
          __builtin_sub_overflow(0, lval, &result))
        return (False);
      break;

    case T_PLUS:
    case T_MINUS:
    case T_MULT:
    case T_DIV:
    case T_MOD:
    case T_EXP:
      if (EvalExpValue(CellInfo0(top), &lval) == False ||
          EvalExpValue(CellInfo1(top), &rval) == False)
        return (False);

      switch (CellType(top)) {
      case T_PLUS:
        if (__builtin_add_overflow(lval, rval, &result))
          return (False);
        break;
      case T_MINUS:
        if (__builtin_sub_overflow(lval, rval, &result))
          return (False);
        break;
      case T_MULT:
        if (__builtin_mul_overflow(lval, rval, &result))
          return (False);
        break;
      case T_DIV:
      case T_MOD:
        if (rval == 0 || (lval == INT_MIN && rval == -1))
          return (False);
        result = CellType(top) == T_DIV ? lval / rval : lval % rval;
        break;
      default: // T_EXP
        if (rval < 0)
          return (False);
        result = 1;
        while (rval != 0) {
          if ((rval & 1) && __builtin_mul_overflow(result, lval, &result))
            return (False);
          rval /= 2;
          if (rval != 0 && __builtin_mul_overflow(lval, lval, &lval))
            return (False);
        }
        break;
      }
      break;

    case T_NATDIGIT:
      return (readDecimal(CellStr(top), CellStr(top) + strlen(CellStr(top)), ret));

    case T_WIDTH_BINDIGIT:
    case T_WIDTH_OCTDIGIT:
    case T_WIDTH_DECDIGIT:
    case T_WIDTH_HEXDIGIT:
    {
      const char *ptr = strchr(CellStr(top), '\'') + 2;
      int width = literalWidth(CellStr(top));
      unsigned int value = 0, mask;
      unsigned int base;

      if (width < 1)
        return (False);
      if (width >= (int)(sizeof(value) * CHAR_BIT))
        mask = UINT_MAX;
      else
        mask = (1U << width) - 1U;
      switch (CellType(top)) {
      case T_WIDTH_BINDIGIT: base = 2; break;
      case T_WIDTH_OCTDIGIT: base = 8; break;
      case T_WIDTH_DECDIGIT: base = 10; break;
      default: base = 16; break;
      }

      for (; *ptr != '\0'; ptr++) {
        unsigned int digit;
        if (*ptr == '_')
          continue;
        if (*ptr >= '0' && *ptr <= '9')
          digit = *ptr - '0';
        else if (*ptr >= 'A' && *ptr <= 'F')
          digit = *ptr - 'A' + 10;
        else if (*ptr >= 'a' && *ptr <= 'f')
          digit = *ptr - 'a' + 10;
        else
          return (False);
        if (digit >= base || (mask == UINT_MAX && value > (UINT_MAX - digit) / base))
          return (False);
        value = (value * base + digit) & mask;
      }
      if (value > INT_MAX)
        return (False);
      result = (int)value;
      break;
    }

    default:
      return (False);
    }

    *ret = result;
    return (True);
  }

  // check if an output signal is referred in expressions etc.
  // parameter:
  // top:     Top of parse tree
  // signal:  Top of signal list
  // (return: SigRefer marks in the signal list will be set)
  void ChkEvalOutput(TCELLPNT top, SIGLIST * signal) {
    if (top == NULLCELL || signal == NULLSIG)
      return;

    switch (CellType(top)) {
    case N_DUMMY:
    case N_PARENTESIS:
    case N_UPLUS:
    case N_UMINUS:
    case T_NOT:            /* T_NOT */
    case T_LOGIC_NOT:      /* T_LOGIC_NOT */
    case N_REDUCTION_AND:  /* N_REDUCTION_AND info0=expression */
    case N_REDUCTION_OR:   /* N_REDUCTION_OR info0=expression */
    case N_REDUCTION_XOR:  /* N_REDUCTION_XOR info0=expression */
    case N_REDUCTION_NAND: /* N_REDUCTION_NAND info0=expression */
    case N_REDUCTION_NOR:  /* N_REDUCTION_NOR info0=expression */
    case N_REDUCTION_XNOR: /* N_REDUCTION_XNOR info0=expression */
      ChkEvalOutput(CellInfo0(top), signal);
      return;

    case T_LOGIC_OR:  /* T_LOGIC_OR */
    case T_LOGIC_AND: /* T_LOGIC_AND */
    case T_OR:        /* T_OR */
    case T_NOR:       /* T_NOR */
    case T_AND:       /* T_AND */
    case T_NAND:      /* T_NAND */
    case T_XOR:       /* T_XOR */
    case T_XNOR:      /* T_XNOR */
    case T_LOGIC_EQ:  /* T_LOGIC_EQ */
    case T_LOGIC_NEQ: /* T_LOGIC_NEQ */
    case T_GE:        /* T_GE */
    case T_LE:        /* T_LE */
    case T_GT:        /* T_GT */
    case T_LS:        /* T_LS */
    case T_RSHIFT:    /* T_RSHIFT */
    case T_LSHIFT:    /* T_LSHIFT */
    case T_PLUS:      /* T_PLUS */
    case T_MINUS:     /* T_MINUS */
    case T_MULT:      /* T_MULT */
    case T_DIV:       /* T_DIV */
    case T_EXP:       /* T_EXP */
    case T_MOD:       /* T_MOD */
      ChkEvalOutput(CellInfo0(top), signal);
      ChkEvalOutput(CellInfo1(top), signal);
      return;

    case T_SELECT:
      ChkEvalOutput(CellInfo0(top), signal);
      ChkEvalOutput(CellInfo1(top), signal);
      ChkEvalOutput(CellInfo2(top), signal);
      return;

    case N_COPY_SIGNAL: /* N_COPY_SIGNAL info0=copy times, info1=expr */
      ChkEvalOutput(CellInfo1(top), signal);
      return;

    case N_CONCATENATION: /* N_CONCATENATION info0=list */
    case N_FUNCTION_CALL: /* N_FUNCTION_CALL info0=list */
    case N_EXPRESSION_DOT_LIST:
    {
      TCELLPNT ptr; // N_EXPRESSION_LIST or N_EXPRESSION_LIST
      for (ptr = CellInfo0(top); ptr != NULLCELL; ptr = NextCell(ptr)) {
        ChkEvalOutput(CellInfo0(ptr), signal);
      }
    }
      return;

    case N_SIGNAL_WIDTH: /* N_SIGNAL_WIDTH info0=width */
    case N_SIGNAL:       /* N_SIGNAL */
    case T_ID:
    case T_SENTENCE: {
      SIGLIST *sigptr;
      if ((sigptr = SearchSignal(signal, CellStr(top))) == NULLSIG)
        return;
      if (SigIsOut(sigptr) == True) {
        SigRefer(sigptr) = True;
      }
    }
      return;

    case T_NATDIGIT:           /* T_NATDIGIT */
    case T_BINDIGIT:           /* T_BINDIGIT */
    case T_OCTDIGIT:           /* T_OCTDIGIT */
    case T_DECDIGIT:           /* T_DECDIGIT */
    case T_HEXDIGIT:           /* T_HEXDIGIT */
    case T_WIDTH_BINDIGIT:     /* T_WIDTH_BINDIGIT */
    case T_WIDTH_OCTDIGIT:     /* T_WIDTH_OCTDIGIT */
    case T_WIDTH_DECDIGIT:     /* T_WIDTH_DECDIGIT */
    case T_WIDTH_HEXDIGIT:     /* T_WIDTH_HEXDIGIT */
    case T_PARAMETER_BINDIGIT: /* T_PARAMETER_BINDIGIT */
    case T_PARAMETER_OCTDIGIT: /* T_PARAMETER_OCTDIGIT */
    case T_PARAMETER_DECDIGIT: /* T_PARAMETER_DECDIGIT */
    case T_PARAMETER_HEXDIGIT: /* T_PARAMETER_HEXDIGIT */
    case T_GENERIC_BINDIGIT:   /* T_GENERIC_BINDIGIT */
    case T_GENERIC_OCTDIGIT:   /* T_GENERIC_OCTDIGIT */
    case T_GENERIC_DECDIGIT:   /* T_GENERIC_DECDIGIT */
    case T_GENERIC_HEXDIGIT:   /* T_GENERIC_HEXDIGIT */
    default:
      break;
    }
    return;
  }

  //////////////////////////////////////////////////////////////////////
  // Write PASS1 output
  //////////////////////////////////////////////////////////////////////

  // print tabs
  // parameter:
  // fp: Output file pointer
  // id: Number of tabs
  static void fprintfTab(FILE * fp, int indent) {
    register int i;
    for (i = 0; i < indent; i++)
      fprintf(fp, "  ");
  }

  // print warnings
  // parameter:
  // fp:   Output file pointer
  // line: HDL line number
  // msg:  Warning message. Format: "%s\0%s" where the first string is
  //warning number and the second is message body.
  static void fprintfWarning(FILE * fp, int line, char *msg) {
    char *msg_top, *id;
    id = msg;
    for (msg_top = msg; *msg_top != '\0'; msg_top++)
      ;
    msg_top++;

    if (line > 0) {
      fprintf(fp, "\n-- WARNING(%s) in line %d: %s\n", id, line, msg_top);
      fprintf(stderr, "WARNING(%s) in line %d: %s\n", id, line, msg_top);
    } else {
      fprintf(fp, "\n-- WARNING(%s): %s\n", id, msg_top);
      fprintf(stderr, "WARNING(%s): %s\n", id, msg_top);
    }
  }

  // print signal name (append prefix/suffix, if necessary)
  // parameter:
  // fp:       Output file pointer
  // name:     Signal name
  // funcname: Function name, if priting function definition.
  //Otherwise NULL.
  void fprintfSigName(FILE * fp, char *name, char *funcname) {
    if (name == NULLSTR)
      return;
    if (funcname == NULLSTR || strcmp(name, funcname)) {
      if (topchar(name) == '_')
        fprintf(fp, "%s", UNDERSCORE_PREFIX);
      fprintf(fp, "%s", name);
      if (lastchar(name) == '_')
        fprintf(fp, "%s", UNDERSCORE_SUFFIX);
    } else { // the given signal is function return variable
      fprintf(fp, "%s%s", name, FUNCRET_SUFFIX);
    }
  }

  // print internal wire/reg
  // parameter:
  // fp:     Output file pointer
  // top:    Top of parse tree of signal name list
  // signal: Top of signal list
  void fprintfValidSigDef(FILE * fp, TCELLPNT top, SIGLIST * signal) {
    TCELLPNT ptr;
    Boolean isfirst;
    if (top == NULLCELL || signal == NULLSIG)
      return;
    if (CellType(top) != N_EXPRESSION_LIST)
      return;
    for (ptr = top, isfirst = True; ptr != NULLCELL; ptr = NextCell(ptr)) {
      if (CellType(CellInfo0(ptr)) != N_SIGNAL)
        continue;
      if (IsInOut(signal, CellStr(CellInfo0(ptr))) == True)
        continue;

      if (isfirst == False)
        fprintf(fp, ", ");
      isfirst = False;

      fprintfSigName(fp, CellStr(CellInfo0(ptr)), (char *)NULL);
    }
  }

  // print comments
  // parameter:
  // fp:      Output file pointer
  // top:     Top of comment list
  // linenum: HDL line number (NOTE: comments UNTIL this line will be
  //printed)
  // pretab: Tab number (usually 0)
  // return: True if some comments are printed out.
  static Boolean fprintfComment(FILE * fp, COMMENTLIST * top, int linenum,
                                int pretab) {
    register COMMENTLIST *ptr;
    register Boolean retval;
    if (top == (COMMENTLIST *)NULL || linenum <= 0)
      return (False);
    for (ptr = top, retval = False; NextComment(ptr) != (COMMENTLIST *)NULL;
         ptr = NextComment(ptr)) {
      register int i;
      if (CommentPrn(ptr) == True)
        continue;
      if (linenum > 0 && linenum < CommentLine(ptr))
        return (retval);
      if (*(CommentStr(ptr)) != '\n') {
        for (i = 0; i < pretab; i++)
          fprintf(fp, "  ");
      }
      fprintf(fp, "%s", CommentStr(ptr));
      CommentPrn(ptr) = True;
      retval = True;
    }
    return (retval);
  }

  // Print a based literal with Verilog's zero extension and truncation.
  static void fprintfLiteral(FILE *fp, TCELLPNT top, int logic) {
    const char *str = CellStr(top);
    const char *base = strchr(str, '\'') + 1;
    const char *digit = base + 1;
    size_t length = strlen(digit), used = 0, capacity, i;
    int width = base == str + 1 ? 32 : literalWidth(str);
    int group = 0;
    char pad = '0', *bits;

    if (width < 1) {
      fprintfError("Invalid literal width.", CellLine(top));
      return;
    }
    switch (*base) {
    case 'b': case 'B': group = 1; break;
    case 'o': case 'O': group = 3; break;
    case 'h': case 'H': group = 4; break;
    }

    // Store only supplied bits, least significant first. VHDL pads the rest.
    capacity = length > (size_t)width / 4 ? (size_t)width : length * 4;
    bits = (char *)malloc(capacity);
    if (bits == NULLSTR) {
      fprintfError("Can not allocate literal bits.", CellLine(top));
      return;
    }
    if (group == 0 && (*digit < '0' || *digit > '9')) {
      pad = *digit == 'x' || *digit == 'X' ? 'X' : 'Z';
      bits[used++] = pad;
    } else if (group == 0) {
      for (; *digit != '\0'; digit++) {
        unsigned int carry;
        if (*digit == '_')
          continue;
        carry = *digit - '0';
        for (i = 0; i < used; i++) {
          carry += (bits[i] - '0') * 10;
          bits[i] = '0' + (carry & 1U);
          carry >>= 1;
        }
        while (carry != 0 && used < capacity) {
          bits[used++] = '0' + (carry & 1U);
          carry >>= 1;
        }
      }
    } else {
      for (i = length; i > 0 && used < capacity; i--) {
        int bit, value;
        char ch = digit[i - 1];

        if (ch == '_')
          continue;
        if (ch == 'x' || ch == 'X')
          pad = 'X';
        else if (ch == 'z' || ch == 'Z' || ch == '?')
          pad = 'Z';
        else
          pad = '0';

        if (ch >= '0' && ch <= '9')
          value = ch - '0';
        else if (ch >= 'a' && ch <= 'f')
          value = ch - 'a' + 10;
        else if (pad == '0')
          value = ch - 'A' + 10;
        else
          value = 0;

        for (bit = 0; bit < group && used < capacity; bit++)
          bits[used++] = pad == '0' ? '0' + ((value >> bit) & 1) : pad;
      }
    }

    if (logic != 0)
      fprintf(fp, width == 1 ? "(" : "((or std_logic_vector'(");
    if (width == 1) {
      fprintf(fp, "'%c'", used == 0 ? pad : bits[0]);
    } else {
      if (used < (size_t)width)
        fprintf(fp, "%d%sB", width, pad == '0' ? "" : "S");
      fprintf(fp, "\"");
      if (used == 0)
        fprintf(fp, "%c", pad);
      while (used > 0)
        fprintf(fp, "%c", bits[--used]);
      fprintf(fp, "\"");
    }
    if (logic != 0) {
      if (width == 1)
        fprintf(fp, " = '1')");
      else
        fprintf(fp, ")) = '1')");
    }
    free(bits);
  }

  // Find expressions that produce a single std_logic value.
  static Boolean isScalarReplication(TCELLPNT top) {
    if (top == NULLCELL)
      return (False);
    switch (CellType(top)) {
    case N_PARENTESIS:
    case N_DUMMY:
      return (isScalarReplication(CellInfo0(top)));
    case N_EXPRESSION_DOT_LIST:
      return (NextCell(top) == NULLCELL && isScalarReplication(CellInfo0(top)) == True
              ? True : False);
    case T_WIDTH_BINDIGIT:
    case T_WIDTH_OCTDIGIT:
    case T_WIDTH_DECDIGIT:
    case T_WIDTH_HEXDIGIT:
      return (literalWidth(CellStr(top)) == 1 ? True : False);
    default:
      return (False);
    }
  }

  // Short repeats can be written directly without a helper function.
  static Boolean useReplicationHelper(TCELLPNT top) {
    int count;
    return (isScalarReplication(CellInfo1(top)) == False &&
            (EvalExpValue(CellInfo0(top), &count) == False || count < 2 || count > 16)
            ? True : False);
  }

  // Check for a replication expression in a module's statements.
  static Boolean usesReplication(TCELLPNT top) {
    for (; top != NULLCELL; top = NextCell(top)) {
      if ((CellType(top) == N_COPY_SIGNAL && useReplicationHelper(top) == True) ||
          usesReplication(CellInfo0(top)) == True ||
          usesReplication(CellInfo1(top)) == True ||
          usesReplication(CellInfo2(top)) == True ||
          usesReplication(CellInfo3(top)) == True ||
          usesReplication(CellInfo4(top)) == True ||
          usesReplication(CellInfo5(top)) == True)
        return (True);
    }
    return (False);
  }

  // Emit the overloads used to replicate a vector or a single bit.
  static void fprintfReplication(FILE *fp) {
    fprintf(fp, "  function \\v2v.replicate\\(count : natural; value : std_logic_vector)\n");
    fprintf(fp, "    return std_logic_vector is\n");
    fprintf(fp, "    variable result : std_logic_vector(count * value'length - 1 downto 0);\n");
    fprintf(fp, "  begin\n");
    fprintf(fp, "    for i in 1 to count loop\n");
    fprintf(fp, "      result(i * value'length - 1 downto (i - 1) * value'length) := value;\n");
    fprintf(fp, "    end loop;\n");
    fprintf(fp, "    return result;\n");
    fprintf(fp, "  end function;\n\n");
    fprintf(fp, "  function \\v2v.replicate\\(count : natural; value : std_logic)\n");
    fprintf(fp, "    return std_logic_vector is\n");
    fprintf(fp, "    variable result : std_logic_vector(count - 1 downto 0) := (others => value);\n");
    fprintf(fp, "  begin\n");
    fprintf(fp, "    return result;\n");
    fprintf(fp, "  end function;\n\n");
  }

  static void fprintfVHDL(FILE *fp, Boolean sw, TCELLPNT top, SIGLIST *signal,
                          COMMENTLIST *com, COMPONENTLIST *cmp, int indent,
                          int *flag0, TCELLPNT *flag1, int *flag2, char **flag3,
                          int *flag4, int *flag5);

  // Declare nested array types from the innermost dimension outwards.
  static int fprintfArrayType(FILE *fp, TCELLPNT range, TCELLPNT packed, int indent) {
    int inner = -1, type, flag0 = 0, flag2 = 0, flag4 = 0, flag5 = 0;
    TCELLPNT flag1 = NULLCELL;
    char *flag3 = NULLSTR;

    if (range == NULLCELL) {
      range = packed;
      packed = NextCell(packed);
    } else if (NextCell(range) != NULLCELL)
      inner = fprintfArrayType(fp, NextCell(range), packed, indent);

    if (inner < 0 && packed != NULLCELL && NextCell(packed) != NULLCELL)
      inner = fprintfArrayType(fp, NULLCELL, packed, indent);
    type = SysidA++;
    fprintfTab(fp, indent);
    fprintf(fp, "type v2v_array_%d_t is array (", type);
    fprintfVHDL(fp, True, range, NULLSIG, NULL, NULLCMP, indent, &flag0,
                &flag1, &flag2, &flag3, &flag4, &flag5);
    fprintf(fp, ") of ");
    if (inner >= 0)
      fprintf(fp, "v2v_array_%d_t", inner);
    else if (packed == NULLCELL)
      fprintf(fp, "std_logic");
    else {
      fprintf(fp, "std_logic_vector(");
      fprintfVHDL(fp, True, packed, NULLSIG, NULL, NULLCMP, indent, &flag0,
                  &flag1, &flag2, &flag3, &flag4, &flag5);
      fprintf(fp, ")");
    }
    fprintf(fp, ";\n");
    return (type);
  }

  // A plain vector address needs conversion to an integer VHDL index.
  static Boolean isVectorAddress(TCELLPNT address, TCELLPNT declarations) {
    TCELLPNT name, packed;
    int left, right;

    while (address != NULLCELL &&
           (CellType(address) == N_PARENTESIS ||
            (CellType(address) == N_EXPRESSION_DOT_LIST && NextCell(address) == NULLCELL)))
      address = CellInfo0(address);
    if (address == NULLCELL || CellType(address) != N_SIGNAL)
      return (False);

    for (; declarations != NULLCELL; declarations = NextCell(declarations)) {
      switch (CellType(declarations)) {
      case T_INPUT:
      case T_OUTPUT:
      case T_INOUT:
      case T_REG:
      case T_WIRE:
      case N_CONCURRENCE:
        packed = CellInfo0(declarations);
        if (packed != NULLCELL && CellInfo2(declarations) == NULLCELL &&
            EvalExpValue(CellInfo0(packed), &left) == True &&
            EvalExpValue(CellInfo1(packed), &right) == True &&
            llabs((long long)left - right) < 31) {
          for (name = CellInfo1(declarations); name != NULLCELL; name = NextCell(name)) {
            if (CellType(name) == N_EXPRESSION_LIST &&
                CellInfo0(name) != NULLCELL && CellStr(CellInfo0(name)) != NULLSTR &&
                strcmp(CellStr(address), CellStr(CellInfo0(name))) == 0)
              return (True);
          }
        }
        break;
      default:
        break;
      }
    }
    return (False);
  }

  // Find a constant imported into this module, or explicitly qualified.
  static Boolean importsMember(const char *package, const char *member) {
    TCELLPNT item;
    size_t length = strlen(package);

    if (PackageOwner != NULLCELL)
      return (False);
    for (item = ModuleBody; item != NULLCELL; item = NextCell(item)) {
      const char *path;
      if (CellType(item) != T_IMPORT)
        continue;
      path = CellStr(CellInfo0(item));
      if (CellInfo1(item) != NULLCELL) {
        if (!strcmp(path, package))
          return (True);
      } else if (!strncmp(path, package, length) && !strncmp(path + length, "::", 2) &&
                 !strcmp(path + length + 2, member))
        return (True);
    }
    return (False);
  }

  static Boolean scopeDeclares(const char *name, TCELLPNT declarations) {
    TCELLPNT item, id;
    for (; declarations != NULLCELL; declarations = NextCell(declarations)) {
      switch (CellType(declarations)) {
      case T_INPUT:
      case T_OUTPUT:
      case T_INOUT:
      case T_REG:
      case T_WIRE:
      case T_INTEGER:
      case N_CONCURRENCE:
      case T_PARAMETER:
      case N_GENERIC_PARAMETER:
        for (item = CellInfo1(declarations); item != NULLCELL; item = NextCell(item)) {
          id = CellInfo0(item);
          if (id != NULLCELL && CellType(id) == N_EXPRESSION_DOT_LIST &&
              NextCell(id) == NULLCELL)
            id = CellInfo0(id);
          if (id != NULLCELL && CellStr(id) != NULLSTR && !strcmp(CellStr(id), name))
            return (True);
        }
        break;
      default:
        break;
      }
    }
    return (False);
  }

  static TCELLPNT packageMember(const char *name, TCELLPNT *owner) {
    const char *scope = strstr(name, "::");
    const char *member = scope == NULLSTR ? name : scope + 2;
    TCELLPNT pkg, decl, value, match = NULLCELL;

    if (scope == NULLSTR && HasPackages == False)
      return (NULLCELL);
    if (scope == NULLSTR && PackageOwner == NULLCELL &&
        (scopeDeclares(name, ModulePorts) == True ||
         scopeDeclares(name, ModuleGenerics) == True ||
         scopeDeclares(name, ModuleBody) == True))
      return (NULLCELL);

    for (pkg = ParseTreeTop; pkg != NULLCELL; pkg = NextCell(pkg)) {
      const char *pkgname;
      if (CellType(pkg) != T_PACKAGE)
        continue;
      pkgname = CellStr(CellInfo0(pkg));
      if (scope != NULLSTR) {
        if ((size_t)(scope - name) != strlen(pkgname) ||
            strncmp(name, pkgname, scope - name) != 0)
          continue;
      } else if (pkg != PackageOwner && importsMember(pkgname, member) == False)
        continue;

      for (decl = CellInfo1(pkg); decl != NULLCELL; decl = NextCell(decl)) {
        for (value = CellInfo1(decl); value != NULLCELL; value = NextCell(value)) {
          TCELLPNT id = CellInfo0(value);
          if (CellType(id) == N_EXPRESSION_DOT_LIST && NextCell(id) == NULLCELL)
            id = CellInfo0(id);
          if (CellStr(id) == NULLSTR || strcmp(CellStr(id), member))
            continue;
          if (match != NULLCELL) {
            fprintf(stderr, "ERROR: ambiguous package constant %s\n", member);
            ParseError = True;
            return (NULLCELL);
          }
          match = CellInfo1(value);
          *owner = pkg;
        }
      }
    }
    if (match == NULLCELL && scope != NULLSTR) {
      fprintf(stderr, "ERROR: unknown package constant %s\n", name);
      ParseError = True;
    }
    return (match);
  }

  // print VHDL output
  // parameter:
  // fp: Output file pointer
  // sw: print sw: False to disable print (only to traverse
  //parse tree)
  // top:    Top of parse tree
  // signal: Top of signal list
  // com:    Top of comment list
  // cmp:    Top of component list
  // indent: Tab number
  // flag0:  Pointer to (int)flag0, required expression type:
  //logic(1) or arithmetic(0)
  // flag1: Pointer to clock edge node (for async reset)
  // flag2: Pointer to (int)flag2, general purpose variable:
  //inside(1) or outside(0) of always sentence
  // flag3: Pointer to function name, or NULL outside a function
  // flag4: Pointer to (int)flag4, general purpose variable:
  //change name of referred output-signal (1) or not (0)
  // flag5: Pointer to (int)flag5, general purpose variable:
  //inside(1) or outside(0) of procedure definition
  static void fprintfVHDL(FILE * fp, Boolean sw, TCELLPNT top, SIGLIST * signal,
                          COMMENTLIST * com, COMPONENTLIST * cmp, int indent,
                          int *flag0, TCELLPNT *flag1, int *flag2, char **flag3,
                          int *flag4, int *flag5) {
    register int pre_flag0 = *flag0;
    register int pre_flag2 = *flag2;
    register char *pre_flag3 = *flag3;
    register int pre_flag4 = *flag4;
    register int pre_flag5 = *flag5;

    if (top == NULLCELL)
      return;

    switch (CellType(top)) {
    case N_DUMMY:
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5);
      break;

    //////////////////////////////////////////////////////////////////////
    // TOP
    //////////////////////////////////////////////////////////////////////
    case N_DEFINE_DIRECTIVE: /* N_DEFINE_DIRECTIVE info0=name, info1=expression,
                                info2=expression */
      if (sw == True)
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments

      if (CellInfo2(top) == NULLCELL) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintfTab(fp, indent);
        else
          fprintfTab(fp, indent + 1);
        fprintf(fp, "constant ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // name
      }

      if (CellInfo2(top) != NULLCELL) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintfTab(fp, indent);
        else
          fprintfTab(fp, indent + 1);
        fprintf(fp, "type ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // name
        fprintf(fp, " is range ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        fprintf(fp, " downto ");
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (CellInfo1(top) == NULLCELL && CellInfo2(top) == NULLCELL)
        fprintf(fp, " : std_logic := '1'");

      if (CellInfo1(top) != NULLCELL && CellInfo2(top) == NULLCELL) {
        fprintf(fp, " : integer := ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (sw == True) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent + 1) ==
            False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_CELLDEFINE: /* T_CELLDEFINE */
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_ENDCELLDEFINE: /* T_ENDCELLDEFINE */
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_INCLUDE_DIRECTIVE: /* T_INCLUDE info0=ID */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "use work.%s.all;\n", CellStr(CellInfo0(top)));
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_TIMESCALE_DIRECTIVE: /* T_TIMESCALE info0=ID */
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_TIME: /* T_TIME */
      fprintf(fp, "timing()");
      break;

    case N_IFDEF_PROJECT: /* T_IFDEF info0=name, info1=body, info2=else */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintf(fp, "library ieee;\n");
        fprintf(fp, "use ieee.std_logic_1164.all;\n");
        fprintf(fp, "use ieee.numeric_std.all;\n");
        fprintf(fp, "\n");
        fprintf(fp, "package packaging_%d is\n", SysidC++);

        fprintfTab(fp, indent);
        fprintf(fp, "%s_GENERATING_%d : if (%s = '1') generate\n",
                CellStr(CellInfo0(top)), SysidG++, CellStr(CellInfo0(top)));
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);
      }
      if (CellInfo2(top) != NULLCELL) {
        fprintfTab(fp, indent);
        fprintf(fp, "elsif (%s = '0') generate\n", CellStr(CellInfo0(top)));
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);
        fprintfTab(fp, indent);
        fprintf(fp, "end generate;\n");
      }
      if (CellInfo2(top) == NULLCELL) {
        fprintfTab(fp, indent);
        fprintf(fp, "end generate;\n");
      }
      if (sw == True) {
        fprintf(fp, "end package;\n");
      }
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5);
      break;

    case T_PACKAGE:
    case T_IMPORT:
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5);
      break;

    case T_MODULE: /* T_MODULE info1=entity, info2=body */
      ModuleBody = CellInfo2(top);
      ModulePorts = CellType(CellInfo1(top)) == N_COMPACT_ENTITY
                    ? CellInfo2(CellInfo1(top)) : NULLCELL;
      ModuleGenerics = CellType(CellInfo1(top)) == N_COMPACT_ENTITY
                       ? CellInfo1(CellInfo1(top)) : CellInfo2(CellInfo1(top));
      *flag2 = 0;  // (outside of always sentence)
      *flag3 = NULLSTR;  // (outside of function definition)
      *flag4 = 0;  // (unchange name of referred output signal)
      *flag5 = 0;  // (outside of procedure definition)

      if (sw == True) {
        fprintf(fp, "%c%s", REGION_HEAD, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
      }

      fprintfVHDL(fp, sw, CellInfo1(top), CellSig(top), com, CellCmp(top),
                  indent, flag0, flag1, flag2, flag3, flag4, flag5); // entity

      if (sw == True) {
        fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        if (usesReplication(CellInfo2(top)) == True)
          fprintfReplication(fp);
      //fprintfComment(fp, com, CellLine(CellInfo2(top)) - 1, indent); // print remaining comments
      }

      if (CellInfo2(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo2(top), CellSig(top), com, CellCmp(top),
                    indent + 1, flag0, flag1, flag2, flag3, flag4,
                    flag5); // body

      if (sw == True) {
        fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
        fprintf(fp, "end RTL;\n");
        if (NextCell(top) != NULLCELL)
          fprintf(fp, "\n");
        fprintfComment(fp, com, CellLine(CellInfo0(top)), indent); // print remaining comments
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // (next module)
      break;

    case N_FUNCTION_DEFINITION: /* N_FUNCTION_DEFINITION info0=name, info1=out
                                   width, info2=declarations, info3=body */
      *flag3 = CellStr(CellInfo0(top)); // (inside of function definition)

      if (sw == True) {
        fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top), indent);
        fprintfTab(fp, indent);
        fprintf(fp, "function %s (\n", CellStr(CellInfo0(top)));
      }

      fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // declarations

      if (sw == True) {
        fprintfTab(fp, indent);
        if (CellInfo1(top) == NULLCELL)
          fprintf(fp, ") return std_logic is\n");
        if (CellInfo1(top) != NULLCELL)
          fprintf(fp, ") return std_logic_vector is\n");
        fprintfTab(fp, indent + 1);
        if (CellInfo1(top) == NULLCELL)
          fprintf(fp, "variable %s%s : std_logic;\n", CellStr(CellInfo0(top)),
                  FUNCRET_SUFFIX);
        if (CellInfo1(top) != NULLCELL) {
          fprintf(fp, "variable %s%s : std_logic_vector (",
                  CellStr(CellInfo0(top)), FUNCRET_SUFFIX);
          fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1,
                      flag0, flag1, flag2, flag3, flag4, flag5); // out width
          fprintf(fp, ");\n");
        }
        fprintfTab(fp, indent);
        fprintf(fp, "begin\n");
      }

      fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfTab(fp, indent + 1);
        fprintf(fp, "return %s%s;\n", CellStr(CellInfo0(top)), FUNCRET_SUFFIX);

        fprintfTab(fp, indent);
        fprintf(fp, "end %s;\n\n", CellStr(CellInfo0(top)));
      }

      *flag3 = NULLSTR; // (outside of function definition)
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // (next module)
      break;

    case N_TASK_DEFINITION: /* N_TASK_DEFINITION info0=name, info1=declarations,
                               info2=body */
      *flag5 = 1; // (inside of procedure definition)

      if (sw == True) {
        fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top), indent);
        fprintfTab(fp, indent);
        fprintf(fp, "procedure %s (\n", CellStr(CellInfo0(top)));
      }

      if (CellInfo1(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // declarations

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, ") is\n");
        fprintfTab(fp, indent);
        fprintf(fp, "begin\n");
      }

      fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, "end %s;\n\n", CellStr(CellInfo0(top)));
      }

      *flag5 = 0; // (outside of procedure definition)
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // (next module)
      break;

    //////////////////////////////////////////////////////////////////////
    // entity
    //////////////////////////////////////////////////////////////////////
    case N_FULL_ENTITY: /* N_FULL_ENTITY info0=name, info1=list(port), info2=list(generic) */
      if (sw == True) {
        fprintf(fp, "library ieee;\n");
        fprintfTab(fp, indent);
        fprintf(fp, "use ieee.std_logic_1164.all;\n");
        fprintfTab(fp, indent);
        fprintf(fp, "use ieee.numeric_std.all;\n");
        fprintf(fp, "\n");
        fprintfTab(fp, indent);
        fprintf(fp, "entity %s is\n", CellStr(CellInfo0(top)));
      }

      if (sw == True) {
        if (CellInfo2(top) != NULLCELL) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "generic (\n");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 2,
                      flag0, flag1, flag2, flag3, flag4, flag5); // list
          fprintf(fp, "  );\n");
        }

        if (CellInfo1(top) != NULLCELL) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "port (\n");
          fprintf(fp, "%c%s", REGION_SEP, REGION_MARK);
          fprintfComment(fp, com, CellLine(CellInfo1(top)), indent);
          fprintf(fp, "  );\n");
        }

        fprintfTab(fp, indent);
        fprintf(fp, "end %s;\n", CellStr(CellInfo0(top)));
        fprintf(fp, "\n");
        fprintfTab(fp, indent);
        fprintf(fp, "architecture RTL of %s is\n", CellStr(CellInfo0(top)));
      }
      break;

    case N_COMPACT_ENTITY: /* N_COMPACT_ENTITY info0=name, info1=list(generic),
                              info2=list(port) */
      if (sw == True) {
        fprintf(fp, "library ieee;\n");
        fprintfTab(fp, indent);
        fprintf(fp, "use ieee.std_logic_1164.all;\n");
        fprintfTab(fp, indent);
        fprintf(fp, "use ieee.numeric_std.all;\n");
        fprintf(fp, "\n");
        fprintfTab(fp, indent);
        fprintf(fp, "entity %s is\n", CellStr(CellInfo0(top)));
      }

      if (sw == True) {
        if (CellInfo1(top) != NULLCELL) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "generic (\n");
          fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 2,
                      flag0, flag1, flag2, flag3, flag4, flag5); // list
          fprintf(fp, "  );\n");
        }

        if (CellInfo2(top) != NULLCELL) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "port (\n");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1,
                      flag0, flag1, flag2, flag3, flag4, flag5); // list
          fprintf(fp, "%c%s", REGION_SEP, REGION_MARK);
          fprintf(fp, "  );\n");
        }

        fprintfTab(fp, indent);
        fprintf(fp, "end %s;\n", CellStr(CellInfo0(top)));
        fprintf(fp, "\n");
        fprintfTab(fp, indent);
        fprintf(fp, "architecture RTL of %s is\n", CellStr(CellInfo0(top)));
      }
      break;

    case T_INPUT: /* T_INPUT info0=width, info1=name */
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_IO, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent + 1);
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        if (pre_flag3 == NULLSTR) // outside of function def
          fprintf(fp, " : in ");
        else
          fprintf(fp, " : ");

        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (sw == True && CellInfo0(top) == NULLCELL)
        fprintf(fp, "std_logic");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (sw == True) {
        if ((pre_flag3 == NULLSTR && pre_flag5 == 0) || NextCell(top) != NULLCELL)
          fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_OUTPUT: /* T_OUTPUT info0=width, info1=name */
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_IO, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent + 1);
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        if (pre_flag3 == NULLSTR) // outside of function def
          fprintf(fp, " : out ");
        else
          fprintf(fp, " : ");

        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "std_logic");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (sw == True) {
        if ((pre_flag3 == NULLSTR && pre_flag5 == 0) || NextCell(top) != NULLCELL)
          fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      // write referred output signals
      if (sw == True && pre_flag3 == NULLSTR && pre_flag5 == 0) {
        TCELLPNT listptr;
        for (listptr = CellInfo1(top); listptr != NULLCELL;
             listptr = NextCell(listptr)) {
          SIGLIST *sigptr;
          TCELLPNT sigcell;
          sigcell = CellInfo0(listptr);
          if (CellType(sigcell) != N_SIGNAL)
            continue;
          if ((sigptr = SearchSignal(signal, CellStr(sigcell))) == NULLSIG)
            continue;
          if (SigRefer(sigptr) == False || SigIsOut(sigptr) == False)
            continue;

          fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
          fprintfTab(fp, indent);
          fprintf(fp, "signal %s%s :", CellStr(sigcell), REFOUTSIG_SUFFIX);
          if (CellInfo0(top) == NULLCELL)
            fprintf(fp, "std_logic;");
          else {
            fprintf(fp, "std_logic_vector(");
            fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                        flag1, flag2, flag3, flag4, flag5); // range
            fprintf(fp, ");");
          }
          fprintf(fp, " -- appended by Verilog2VHDL\n");

          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
          fprintfTab(fp, indent);
          fprintf(fp, "%s <= %s%s;", CellStr(sigcell), CellStr(sigcell),
                  REFOUTSIG_SUFFIX);
          fprintf(fp, " -- appended by Verilog2VHDL\n");
        }
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_INOUT: /* T_INOUT info0=width, info1=name */
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_IO, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent + 1);
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        if (pre_flag3 == NULLSTR) // outside of function def
          fprintf(fp, " : inout ");
        else
          fprintf(fp, " : ");

        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "std_logic");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (sw == True) {
        if ((pre_flag3 == NULLSTR && pre_flag5 == 0) || NextCell(top) != NULLCELL)
          fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_INTEGER: /* T_INTEGER info0=range, info1=name, info2=array(range),
                       info3=expression */
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments

        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintfTab(fp, indent);
        else
          fprintfTab(fp, indent + 1);
        fprintf(fp, "constant ");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        fprintf(fp, " : ");
        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "integer");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (CellInfo3(top) != NULLCELL) {
        fprintf(fp, " := ");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (sw == True)
        fprintf(fp, ";\n");

      else { // (only output signal is defined)
        if (sw == True) {
          fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
          if (pre_flag3 == NULLSTR && pre_flag5 == 0)
            fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
          fprintfComment(fp, com, CellLine(CellInfo1(top)), indent);
        }
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_REG:
    case T_WIRE: /* info0=packed range, info1=name, info2=unpacked ranges */
      if (sw == True) {
        int type = -1;
        int declindent = indent + (pre_flag3 == NULLSTR && pre_flag5 == 0 ? 0 : 1);
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent);
        if (CellInfo2(top) != NULLCELL ||
            (CellInfo0(top) != NULLCELL && NextCell(CellInfo0(top)) != NULLCELL))
          type = fprintfArrayType(fp, CellInfo2(top), CellInfo0(top), declindent);

        fprintfTab(fp, declindent);
        fprintf(fp, "signal ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // name
        fprintf(fp, " : ");
        if (type >= 0)
          fprintf(fp, "v2v_array_%d_t", type);
        else if (CellInfo0(top) == NULLCELL)
          fprintf(fp, "std_logic");
        else {
          fprintf(fp, "std_logic_vector(");
          fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // packed range
          fprintf(fp, ")");
        }
        if (CellInfo3(top) != NULLCELL) {
          fprintf(fp, ";\n");
          fprintfTab(fp, declindent);
          fprintf(fp, "signal ");
          fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // scalar signals
          fprintf(fp, " : std_logic");
        }
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_RANGE: /* N_RANGE info0=from, info1=to */
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // from
      if (CellInfo1(top) != NULLCELL) {
        int left, right;
        if (EvalExpValue(CellInfo0(top), &left) == True &&
            EvalExpValue(CellInfo1(top), &right) == True && left < right)
          fprintf(fp, " to ");
        else
          fprintf(fp, " downto ");
        *flag0 = 0; /* expression:arithmetic */
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // to
      }
      break;

    case N_PROCEDURAL_TIME_GENERIC: /* T_GENERIC info0=expression, info1=body */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
      }

      if (CellInfo0(top) != NULLCELL) {
        fprintf(fp, "wait for ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (CellInfo1(top) == NULLCELL) {
        fprintf(fp, " ns;");
        if (fprintfComment(fp, com, CellLine(top), indent) == False)
          fprintf(fp, "\n");
      }

      if (CellInfo1(top) != NULLCELL) {
        fprintf(fp, " ns;");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_PROCEDURAL_TIME_EXPRESSION: /* T_AT info0=sensitivity, info1=body */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
      }
      if (CellInfo0(top) != NULLCELL) {
        fprintf(fp, "wait until ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // sensitivity
      }

      if (CellInfo1(top) == NULLCELL) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(top), indent) == False)
          fprintf(fp, "\n");
      }

      if (CellInfo1(top) != NULLCELL) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_PARAMETER: /* T_PARAMETER info0=range, info1=parameter */
    case N_GENERIC_PARAMETER: {
      TCELLPNT previous_range = range_parameter;
      range_parameter = CellInfo0(top);

      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // parameter

      range_parameter = previous_range;

      if (sw == True) {
        if (CellType(top) == T_PARAMETER || NextCell(top) != NULLCELL)
          fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
    } break;

    case N_ASSIGN_GENERIC:
    case N_ASSIGN_PARAMETER: /* N_ASSIGN_PARAMETER, info0=name, info1=expression
                                */
      if (sw == True) {
        if (CellType(top) == N_ASSIGN_PARAMETER && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments

        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintfTab(fp, indent);
        else
          fprintfTab(fp, indent + 1);
        if (CellType(top) == N_ASSIGN_PARAMETER)
          fprintf(fp, "constant ");
      }

      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // parameter

      if (range_parameter != NULLCELL) {
        fprintf(fp, " : std_logic_vector(");
        fprintfVHDL(fp, sw, range_parameter, signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      else if (range_parameter == NULLCELL) {
        int width;
        width = EvalExpWidth(CellInfo1(top));
        if (width > 1)
          fprintf(fp, " : std_logic_vector(%d downto 0)", width - 1);
        else if (width == 1)
          fprintf(fp, " : std_logic");
        else
          fprintf(fp, " : integer");
      }

      *flag0 = 0; /* expression:arithmetic */
      fprintf(fp, " := ");
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ";\n");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_ASSIGN: /* T_ASSIGN info0=assign_expression_list */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // assign_expression_list

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_ASSIGN_SIGNAL: /* N_ASSIGN_SIGNAL, info0=name, info1=expression */
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0) {
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
          fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
          fprintfTab(fp, indent);
        }
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      *flag4 = pre_flag4;

      fprintf(fp, " <= ");

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      *flag4 = pre_flag4;

      if (sw == True) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    //////////////////////////////////////////////////////////////////////
    // body
    //////////////////////////////////////////////////////////////////////
    case N_PORT_MAP: /* N_PORT_MAP info0=module, info1=label, info2=generic,
                        info3=list */
      if (sw == True) {
        fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "%s : entity work.%s", CellStr(CellInfo1(top)),
                CellStr(CellInfo0(top)));
        if (CellInfo2(top) != NULLCELL || CellInfo3(top) != NULLCELL)
          fprintf(fp, "\n");
      }

      if (CellInfo2(top) != NULLCELL) {
        if (sw == True) {
          fprintfTab(fp, indent);
          fprintf(fp, "generic map (\n");
        }
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // generic map
        if (sw == True) {
          fprintfTab(fp, indent);
          fprintf(fp, CellInfo3(top) == NULLCELL ? ");" : ")");
          if (fprintfComment(fp, com, CellLine(CellInfo2(top)), indent) ==
              False)
            fprintf(fp, "\n");
        }
      }

      if (CellInfo3(top) != NULLCELL) {
        if (sw == True) {
          fprintfTab(fp, indent);
          fprintf(fp, "port map (\n");
        }
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // map list
        fprintfTab(fp, indent);
        fprintf(fp, ");");
        if (fprintfComment(fp, com, CellLine(CellInfo3(top)), indent) == False)
          fprintf(fp, "\n");
      }
      if (CellInfo2(top) == NULLCELL && CellInfo3(top) == NULLCELL && sw == True)
        fprintf(fp, ";\n");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_NAME:  /* T_ID */
      *flag0 = 0; /* expression:arithmetic */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
      }

      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent - 1) ==
            False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_ALWAYS_BODIES_GENERIC: /* N_ALWAYS_BODIES_GENERIC info0=body */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_EXPRESSION_LIST: /* N_EXPRESSION_LIST info0=expression */
      *flag0 = 0;           /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ", ");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_EXPRESSION_DOT_LIST: /* N_EXPRESSION_DOT_LIST info0=expression */
      if (sw == True && pre_flag0 != 0)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ".");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      if (sw == True && pre_flag0 != 0)
        fprintf(fp, " = '1')");
      break;

    case N_DELAY_TASKCALL: /* N_DELAY_TASKCALL info0=expression,
                              info1=function_or_task */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
      }

      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // function_or_task

      if (CellInfo0(top) != NULLCELL) {
        fprintf(fp, " after ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (sw == True) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(top), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_SIGNAL_LIST: /* N_SIGNAL_LIST info0=expression */
      if (sw == True)
        fprintfTab(fp, indent);
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ", ");
      if (sw == True) {
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_MAP_LIST: /* N_MAP_LIST info0=port, info1=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // port
      if (sw == True)
        fprintf(fp, " => ");
      if (CellInfo1(top) != NULLCELL) {
        *flag0 = 0; /* expression:arithmetic */
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        if (sw == True) {
          if (NextCell(top) != NULLCELL)
            fprintf(fp, ",");
          if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent - 1) ==
              False)
            fprintf(fp, "\n");
        }
      }

      else if (sw == True) {
        fprintf(fp, NextCell(top) != NULLCELL ? "open,\n" : "open\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_TASK_CALL: /* N_TASK_CALL info0=list */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
        fprintf(fp, "%s(", CellStr(top));
      }
      if (CellInfo0(top) != NULLCELL) {
        *flag0 = 0; /* expression:arithmetic */
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // list
        fprintf(fp, ");");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent - 1) ==
            False)
          fprintf(fp, "\n");
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, ");\n");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_ASSIGN: /* T_ASSIGN info2=width, info0=name, info3=array width,
                      info1=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      *flag4 = pre_flag4;

      if (CellInfo2(top) != NULLCELL) {
        fprintf(fp, "(");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ") <= ");
      }
      if (CellInfo3(top) != NULLCELL) {
        fprintf(fp, "(");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // array width
        fprintf(fp, ") <= ");
      } else {
        fprintf(fp, " <= ");
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // expression
      *flag4 = pre_flag4;

      if (sw == True) {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_CONCURRENCE: /* T_WIRE info0=width, info1=name, info2=array width,
                           info3=expression */
      // signal
      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_DEF, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "signal ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // signal
        fprintf(fp, " : ");
      }

      if (CellInfo2(top) != NULLCELL) {
        fprintf(fp, "array (");
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ") of ");
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "std_logic;");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ");");
      }

      if (sw == True) {
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      // assign
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // signal
        fprintf(fp, " <= ");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        fprintf(fp, ";");
      }

      if (sw == True) {
        if (fprintfComment(fp, com, CellLine(CellInfo3(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_SELECT: /* T_SELECT info0=condition, info1=then, info2=else */
      *flag0 = 0;  /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // then
      fprintf(fp, "\n");
      if (sw == True) {
        fprintfTab(fp, indent - 1);
        fprintf(fp, "when ");
      }
      *flag0 = 1; /* expression:logic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // condition
      if (sw == True) {
        fprintf(fp, " else ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // else
      break;

    case N_COMPLEX_IFDEF_MODULE: /* T_IFDEF info0=name, info1=body, info2=name,
                                    info3=else, info4=else */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
      }

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, "COMPLEX_GENERATING_%d : if (%s = '1') generate", SysidG++,
                CellStr(CellInfo0(top)));
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      if (CellInfo1(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, "elsif (%s = '1') generate\n", CellStr(CellInfo2(top)));
      }

      if (CellInfo3(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, "elsif (%s = '0') generate\n", CellStr(CellInfo2(top)));
      }

      if (CellInfo4(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo4(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);

      if (sw == True) {
        fprintfTab(fp, indent);
        fprintf(fp, "end generate;\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5);
      break;

    case N_IFDEF_CASE:   /* T_IFDEF info0=name, info1=body, info2=else */
    case N_IFDEF_MAP:    /* T_IFDEF info0=name, info1=body, info2=else */
    case N_IFDEF_MODULE: /* T_IFDEF info0=name, info1=body, info2=else */
    case N_IFDEF_PORT:   /* T_IFDEF info0=name, info1=body, info2=else */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
      }

      fprintfTab(fp, indent);
      fprintf(fp, "%s_GENERATING_%d : if (%s = '1') generate",
              CellStr(CellInfo0(top)), SysidG++, CellStr(CellInfo0(top)));
      if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
        fprintf(fp, "\n");
      if (CellInfo1(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);

      if (CellInfo2(top) != NULLCELL) {
        fprintfTab(fp, indent);
        fprintf(fp, "elsif (%s = '0') generate\n", CellStr(CellInfo0(top)));
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5);
        fprintfTab(fp, indent);
        fprintf(fp, "end generate;\n");
      }

      if (CellInfo2(top) == NULLCELL) {
        fprintfTab(fp, indent);
        fprintf(fp, "end generate;\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5);
      break;

    case N_PARENTESIS: /* N_PARENTESIS info0=expression */
      fprintf(fp, "(");
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5);
      fprintf(fp, ")");
      break;

    case T_GENVAR:
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // declared by the generate loop
      break;

    case T_GENERATE: /* T_GENERATE info0=body */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);

        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
      }
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_FORK:  /* N_FORK info0=body */
      *flag2 = 1; // (inside of initial sentence)

      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
        fprintf(fp, "forking_%d : process\n", SysidJ++);
        fprintfTab(fp, indent);
        fprintf(fp, "begin\n");
      }

      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfComment(fp, com, CellLine(CellInfo0(top)) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "end process;\n");
      }
      *flag2 = 0; // (outside of initial sentence)
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_INITIAL:              /* N_INITIAL info0=body */
    case N_ALWAYS_IMPLICIT:      /* N_ALWAYS_IMPLICIT info0=body */
    case N_ALWAYS_UNCONDITIONAL: /* N_ALWAYS_UNCONDITIONAL info0=body */
      *flag2 = 1;                // (inside of initial sentence)

      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0) {
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
          fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
          fprintfTab(fp, indent);
          fprintf(fp, "processing_%d : process%s\n", SysidP++,
                  CellType(top) == N_ALWAYS_IMPLICIT ? " (all)" : "");
          fprintfTab(fp, indent);
          fprintf(fp, "begin\n");
        }
      }

      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfComment(fp, com, CellLine(CellInfo0(top)) - 1, indent); // print remaining comments
        if (CellType(top) == N_INITIAL) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "wait;\n");
        }
        fprintfTab(fp, indent);
        fprintf(fp, "end process;\n");
      }
      *flag2 = 0; // (outside of initial sentence)
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_ALWAYS_COMBINATIONAL: /* N_ALWAYS_COMBINATIONAL info0=sensitivity,
                                    info1=body */
    case N_ALWAYS_SYNCRONE_SEQUENCE:  /* N_ALWAYS_SYNCRONE_SEQUENCE
                                         info0=sensitivity, info1=body */
    case N_ALWAYS_ASYNCRONE_SEQUENCE: /* N_ALWAYS_ASYNCRONE_SEQUENCE
                                         info0=sensitivity, info1=body,
                                         info2=sensitivity(reset) */
      *flag2 = 1;                     // (inside of always sentence)
      *flag0 = 0;                     // sensitivity lists contain signal names

      if (sw == True) {
        if (pre_flag3 == NULLSTR && pre_flag5 == 0) {
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
          fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
          fprintfTab(fp, indent);
          fprintf(fp, "processing_%d : process (", SysidP++);
        }
      }
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // sensitivity
      if (sw == True) {
        if (CellType(top) == N_ALWAYS_ASYNCRONE_SEQUENCE) {
          fprintf(fp, ", ");
          fprintfVHDL(fp, sw, CellInfo0(CellInfo2(top)), signal, com, cmp,
                      indent, flag0, flag1, flag2, flag3, flag4,
                      flag5); // sensitivity
        }
        fprintf(fp, ")");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
        if (CellInfo3(top) != NULLCELL)
          fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1,
                      flag0, flag1, flag2, flag3, flag4, flag5); // variable
        fprintfTab(fp, indent);
        fprintf(fp, "begin\n");
      }

      if (CellType(top) == N_ALWAYS_COMBINATIONAL)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
      else if (CellType(top) == N_ALWAYS_SYNCRONE_SEQUENCE) {
        if (sw == True) {
          fprintfTab(fp, indent + 1);
          if (CellType(CellInfo0(top)) == T_POSEDGE) {
            fprintf(fp, "if (rising_edge(");
            fprintfVHDL(fp, sw, CellInfo0(CellInfo0(top)), signal, com, cmp,
                        indent, flag0, flag1, flag2, flag3, flag4,
                        flag5); // sensitivity
            fprintf(fp, ")) then\n");
          }
          if (CellType(CellInfo0(top)) == T_NEGEDGE) {
            fprintf(fp, "if (falling_edge(");
            fprintfVHDL(fp, sw, CellInfo0(CellInfo0(top)), signal, com, cmp,
                        indent, flag0, flag1, flag2, flag3, flag4,
                        flag5); // sensitivity
            fprintf(fp, ")) then\n");
          }
        }
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 2, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
        if (sw == True) {
          fprintfTab(fp, indent + 1);
          fprintf(fp, "end if;\n");
        }
      } else {       /* N_ALWAYS_ASYNCRONE_SEQUENCE */
        TCELLPNT clock = *flag1;
        *flag1 = CellInfo0(top); // clock
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
        *flag1 = clock;
      }

      if (sw == True) {
        fprintfComment(fp, com, CellLine(CellInfo1(top)) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "end process;\n");
      }

      *flag2 = 0; // (outside of always sentence)
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_VARIABLE_PROCESS: /* T_REG info0=range, info1=name,
                                info2=array(range), info3=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "variable ");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        fprintf(fp, " : ");
        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "std_logic");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (CellInfo3(top) != NULLCELL) {
        fprintf(fp, " := ");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (sw == True)
        fprintf(fp, ";\n");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_CONSTANT_PROCESS: /* T_INTEGER info0=range, info1=name,
                                info2=array(range), info3=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "constant ");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // name
      if (sw == True) {
        fprintf(fp, " : ");
        if (CellInfo2(top) != NULLCELL) {
          fprintf(fp, "array (");
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // range
          fprintf(fp, ") of ");
        }
      }

      if (CellInfo0(top) == NULLCELL)
        fprintf(fp, "integer");

      else {
        fprintf(fp, "std_logic_vector(");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // range
        fprintf(fp, ")");
      }

      if (CellInfo3(top) != NULLCELL) {
        fprintf(fp, " := ");
        fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      if (sw == True)
        fprintf(fp, ";\n");

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_POSEDGE: /* T_POSEDGE info0=signal */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      break;

    case T_NEGEDGE: /* T_NEGEDGE info0=signal */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      break;

    case N_SENSITIVITY_LIST: /* N_SENSITIVITY_LIST info0=signal */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ", ");
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next list
      break;

    case N_SENSITIVITY_POSEDGE_LIST: /* N_SENSITIVITY_POSEDGE_LIST info0=signal
                                        */
      fprintf(fp, "rising_edge(");
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      fprintf(fp, ")");
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ", ");
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next list
      break;

    case N_SENSITIVITY_NEGEDGE_LIST: /* N_SENSITIVITY_NEGEDGE_LIST info0=signal
                                        */
      fprintf(fp, "falling_edge(");
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      fprintf(fp, ")");
      if (sw == True && NextCell(top) != NULLCELL)
        fprintf(fp, ", ");
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next list
      break;

    case N_VARIABLE_ASSIGN: /* N_VARIABLE_ASSIGN info0=signal, info1=expression
                               */
    case N_NET_ASSIGN:      /* N_NET_ASSIGN info0=signal, info1=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // signal
      *flag4 = pre_flag4;

      if (CellInfo1(top) != NULLCELL) {
        TCELLPNT target = CellInfo0(top);
        if (CellType(target) == N_EXPRESSION_DOT_LIST && NextCell(target) == NULLCELL)
          target = CellInfo0(target);
        if (CellType(top) == N_VARIABLE_ASSIGN && pre_flag3 != NULLSTR &&
            target != NULLCELL && CellStr(target) != NULLSTR &&
            !strcmp(CellStr(target), pre_flag3))
          fprintf(fp, " := ");
        else
          fprintf(fp, " <= ");
        *flag0 = 0; /* expression:arithmetic */
        *flag4 = 1; /* change referred output name */
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        *flag4 = pre_flag4;
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      else {
        fprintf(fp, ";");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_VARIABLE_DELAY_ASSIGN: /* N_VARIABLE_DELAY_ASSIGN info0=signal,
                                     info1=expression, info2=signal */
    case N_VARIABLE_ASSIGN_DELAY: /* N_VARIABLE_ASSIGN_DELAY info0=signal,
                                     info1=expression, info2=expression */
    case N_NET_DELAY_ASSIGN:      /* N_NET_DELAY_ASSIGN info0=signal,
                                     info1=expression, info2=expression */
    case N_NET_ASSIGN_DELAY:      /* N_NET_ASSIGN_DELAY info0=signal,
                                     info1=expression, info2=expression */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        if (pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfTab(fp, indent);
      }
      if (CellInfo0(top) != NULLCELL) {
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // signal
        fprintf(fp, " <= ");
      }

      if (CellInfo1(top) != NULLCELL) {
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        fprintf(fp, " after ");
      }

      if (CellInfo2(top) != NULLCELL)
        fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression

      if (sw == True) {
        fprintf(fp, " ns;");
        if (fprintfComment(fp, com, CellLine(CellInfo2(top)), indent) == False)
          fprintf(fp, "\n");
      }
      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_IF:          /* T_IF info0=condition, info1=then, info2=else */
    case T_ELSIF:       /* T_ELSIF info0=condition, info1=then, info2=else */
    case N_ASYNCRST_IF: /* N_ASYNCRST_IF info0=condition, info1=then, info2=else
                           */
    {
      Boolean generate = (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
                         ? True : False;
      if (sw == True) {
        if (generate == True)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        if (CellType(top) == T_ELSIF)
          fprintf(fp, "elsif ");
        else {
          if (generate == True) {
            TCELLPNT label = CellInfo5(CellInfo1(top));
            if (label != NULLCELL)
              fprintf(fp, "%s : ", CellStr(label));
            else
              fprintf(fp, "generating_%d : ", SysidG++);
          }
          fprintf(fp, "if ");
        }
      }

      *flag0 = 1; /* expression:logic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // condition
      *flag4 = pre_flag4;

      if (sw == True) {
        if (generate == True)
          fprintf(fp, " generate");
        else
          fprintf(fp, " then");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent - 1) ==
            False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // then

      if (CellInfo2(top) != NULLCELL) {
        if (CellType(top) == N_ASYNCRST_IF) {
          if (sw == True) {
            fprintfTab(fp, indent);
            *flag0 = 0; /* a clock edge takes a signal, not a condition */
            if (CellType(*flag1) == T_POSEDGE) {
              fprintf(fp, "elsif (rising_edge(");
              fprintfVHDL(fp, sw, CellInfo0(*flag1), signal, com,
                          cmp, indent, flag0, flag1, flag2, flag3, flag4,
                          flag5); // sensitivity
              fprintf(fp, ")) then\n");
            }
            if (CellType(*flag1) == T_NEGEDGE) {
              fprintf(fp, "elsif (falling_edge(");
              fprintfVHDL(fp, sw, CellInfo0(*flag1), signal, com,
                          cmp, indent, flag0, flag1, flag2, flag3, flag4,
                          flag5); // sensitivity
              fprintf(fp, ")) then\n");
            }
          }
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1,
                      flag0, flag1, flag2, flag3, flag4, flag5); // else
          if (sw == True) {
            fprintfTab(fp, indent);
            if (generate == True)
              fprintf(fp, "end generate;");
            else
              fprintf(fp, "end if;");
            if (fprintfComment(fp, com, CellLine(CellInfo2(top)), indent) ==
                False)
              fprintf(fp, "\n");
          }
        } else if (CellType(CellInfo2(top)) != T_ELSIF) {
          if (sw == True) {
            fprintfTab(fp, indent);
            if (generate == True)
              fprintf(fp, "else generate");
            else
              fprintf(fp, "else");
            if (fprintfComment(fp, com, CellLine(CellInfo2(top)), indent) ==
                False)
              fprintf(fp, "\n");
          }
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent + 1,
                      flag0, flag1, flag2, flag3, flag4, flag5); // else
        } else {
          fprintfVHDL(fp, sw, CellInfo2(top), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // else
        }
      }

      if (sw == True) {
        if (CellInfo2(top) != NULLCELL)
          fprintfComment(fp, com, CellLine(CellInfo2(top)), indent); // print remaining comments
        if (CellType(top) == T_IF) {
          fprintfTab(fp, indent);
          if (generate == True)
            fprintf(fp, "end generate;\n");
          else
            fprintf(fp, "end if;\n");
        }
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
    } break;

    case T_CASE: /* T_CASE info0=expression, info1=item  */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "case (");
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // condition
      *flag4 = pre_flag4;

      if (sw == True) {
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, ") generate");
        else
          fprintf(fp, ") is");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // item
      else
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // item

      if (sw == True) {
        fprintfTab(fp, indent);
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "end generate;");
        else {
          TCELLPNT choice;
          for (choice = CellInfo1(top); choice != NULLCELL;
               choice = NextCell(choice)) {
            if (CellType(choice) == N_CASE &&
                CellType(CellInfo0(choice)) == T_DEFAULT)
              break;
          }
          if (choice == NULLCELL) {
            fprintf(fp, "when others => null;\n");
            fprintfTab(fp, indent);
          }
          fprintf(fp, "end case;");
        }
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_CASE: /* N_CASE info0=condition expression, info1=body  */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "when ");
      }
      *flag0 = 0; /* expression:arithmetic */
      if (CellType(CellInfo0(top)) == T_DEFAULT) {
        if (sw == True)
          fprintf(fp, "others");
      } else {
        TCELLPNT ptr;
        for (ptr = CellInfo0(top); ptr != NULLCELL; ptr = NextCell(ptr)) {
          if (sw == True && ptr != CellInfo0(top))
            fprintf(fp, " | ");
          fprintfVHDL(fp, sw, CellInfo0(ptr), signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5); // choice
        }
      }
      if (sw == True) {
        fprintf(fp, " =>\n");
        fprintfComment(fp, com, CellLine(CellInfo0(top)), indent); // print remaining comments
      }

      if (CellInfo1(top) != NULLCELL) {
        fprintfComment(fp, com, CellLine(CellInfo1(top)), indent); // print remaining comments
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                    flag1, flag2, flag3, flag4, flag5); // body
      }

      if (CellInfo1(top) == NULLCELL) {
        fprintfTab(fp, indent + 1);
        fprintf(fp, "null;\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next item
      break;

    case N_FOREVER: /* N_FOREVER info0=body */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_FOR: /* T_FOR info0=initialization, info1=condition,
                   info2=actualization, info3=body */
    {
      Boolean generate = (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
                         ? True : False;
      if (sw == True) {
        if (generate == True)
          fprintf(fp, "%c%s", REGION_BODY, REGION_MARK);
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        *flag0 = 0;             /* expression:arithmetic */
        *flag4 = 1;             /* change referred output name */
        fprintfTab(fp, indent);
        if (generate == True) {
          TCELLPNT label = CellInfo5(CellInfo3(top));
          if (label != NULLCELL)
            fprintf(fp, "%s : ", CellStr(label));
          else
            fprintf(fp, "generating_%d : ", SysidG++);
        }
        fprintf(fp, "for ");
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // initialization
        *flag4 = pre_flag4;
      }

      if (CellType(CellInfo1(top)) == N_FOR_CONDITION_GE)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // condition
      if (CellType(CellInfo1(top)) == N_FOR_CONDITION_GT)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // condition
      if (CellType(CellInfo1(top)) == N_FOR_CONDITION_LE)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // condition
      if (CellType(CellInfo1(top)) == N_FOR_CONDITION_LS)
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // condition

      if (sw == True) {
        if (generate == True)
          fprintf(fp, " generate");
        else
          fprintf(fp, " loop");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent - 2) ==
            False)
          fprintf(fp, "\n");
      }

      *flag0 = 0; /* expression:arithmetic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo3(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body
      *flag4 = pre_flag4;

      if (sw == True) {
        fprintfTab(fp, indent);
        if (generate == True)
          fprintf(fp, "end generate;");
        else
          fprintf(fp, "end loop;");
        if (fprintfComment(fp, com, CellLine(CellInfo3(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
    } break;

    case N_FOR_INITIALIZATION: /* N_FOR_INITIALIZATION, info0=name,
                                  info1=expression */
      if (sw == True) {
        fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // name
        fprintf(fp, " in ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_FOR_CONDITION_GE: /* N_FOR_CONDITION_GE, info0=name, info1=expression
                                */
      if (sw == True) {
        fprintf(fp, " to ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_FOR_CONDITION_GT: /* N_FOR_CONDITION_GT, info0=name, info1=expression
                                */
      if (sw == True) {
        fprintf(fp, " to ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        fprintf(fp, " - 1");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_FOR_CONDITION_LE: /* N_FOR_CONDITION_LE, info0=name, info1=expression
                                */
      if (sw == True) {
        fprintf(fp, " downto ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_FOR_CONDITION_LS: /* N_FOR_CONDITION_LS, info0=name, info1=expression
                                */
      if (sw == True) {
        fprintf(fp, " downto ");
        fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        fprintf(fp, " + 1");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_REPEAT: /* T_REPEAT info0=condition, info1=body */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "for repeat in 1 to ");
      }

      *flag0 = 0; /* expression:logic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // condition

      if (sw == True) {
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, " generate");
        else
          fprintf(fp, " loop");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfTab(fp, indent);
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "end generate;");
        else
          fprintf(fp, "end loop;");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case N_WHILE: /* T_WHILE info0=condition, info1=body */
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "while (");
      }

      *flag0 = 1; /* expression:logic */
      *flag4 = 1; /* change referred output name */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // condition
      *flag4 = pre_flag4;
      fprintf(fp, ")");

      if (sw == True) {
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, " generate");
        else
          fprintf(fp, " loop");
        if (fprintfComment(fp, com, CellLine(CellInfo0(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent + 1, flag0,
                  flag1, flag2, flag3, flag4, flag5); // body

      if (sw == True) {
        fprintfTab(fp, indent);
        if (pre_flag2 == 0 && pre_flag3 == NULLSTR && pre_flag5 == 0)
          fprintf(fp, "end generate;");
        else
          fprintf(fp, "end loop;");
        if (fprintfComment(fp, com, CellLine(CellInfo1(top)), indent) == False)
          fprintf(fp, "\n");
      }

      fprintfVHDL(fp, sw, NextCell(top), signal, com, cmp, indent, flag0, flag1,
                  flag2, flag3, flag4, flag5); // next case
      break;

    case T_DEFAULT:
      if (sw == True)
        fprintf(fp, "others");
      break;

    //////////////////////////////////////////////////////////////////////
    // expression
    //////////////////////////////////////////////////////////////////////
    case T_LOGIC_OR: /* T_LOGIC_OR */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " or ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LOGIC_AND: /* T_LOGIC_AND */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " and ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_OR: /* T_OR */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " or ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_NOR: /* T_NOR */
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " nor ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      break;

    case T_AND: /* T_AND */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " and ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_NAND: /* T_NAND */
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " nand ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      break;

    case T_XOR: /* T_XOR */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " xor ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_XNOR: /* T_XNOR */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " xnor ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LOGIC_EQ: /* T_LOGIC_EQ */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0;    /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " = ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LOGIC_NEQ: /* T_LOGIC_NEQ */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0;     /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " /= ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_GE:    /* T_GE */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " <= ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LE:    /* T_LE */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " >= ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_GT:    /* T_GT */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " < ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LS:    /* T_LS */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " > ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_RSHIFT: /* T_RSHIFT */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0;  /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " srl ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_LSHIFT: /* T_LSHIFT */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0;  /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " sll ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_PLUS:  /* T_PLUS */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, "+");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_MINUS: /* T_MINUS */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, "-");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_MULT:  /* T_MULT */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, "*");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_DIV:   /* T_DIV */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, "/");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_EXP:   /* T_EXP */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, "**");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_MOD:   /* T_MOD */
      if (sw == True)
        fprintf(fp, "(");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      if (sw == True)
        fprintf(fp, " rem ");
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo1(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write R
      if (sw == True)
        fprintf(fp, ")");
      break;

    case N_UPLUS:
    case N_UMINUS:
      *flag0 = 0; /* expression:arithmetic */
      if (sw == True)
        fprintf(fp, CellType(top) == N_UMINUS ? "(-" : "(+");
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5);
      if (sw == True)
        fprintf(fp, ")");
      break;

    case T_NOT: /* T_NOT */
      if (sw == True)
        fprintf(fp, "not ");
      *flag0 = pre_flag0;
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5);
      break;

    case T_LOGIC_NOT: /* T_LOGIC_NOT */
      if (sw == True)
        fprintf(fp, "not ");
      *flag0 = 1; /* expression:logic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5);
      break;

    case N_REDUCTION_AND: /* N_REDUCTION_AND info0=expression */
      *flag0 = 0;         /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "and ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case N_REDUCTION_OR: /* N_REDUCTION_OR info0=expression */
      *flag0 = 0;        /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "or ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case N_REDUCTION_XOR: /* N_REDUCTION_XOR info0=expression */
      *flag0 = 0;         /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "xor ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case N_REDUCTION_NAND: /* N_REDUCTION_NAND info0=expression */
      *flag0 = 0;          /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "nand ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case N_REDUCTION_NOR: /* N_REDUCTION_NOR info0=expression */
      *flag0 = 0;         /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "nor ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case N_REDUCTION_XNOR: /* N_REDUCTION_XNOR info0=expression */
      *flag0 = 0;          /* expression:arithmetic */
      if (sw == True) {
        fprintf(fp, "xnor ");
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // write L
      break;

    case T_NATDIGIT: /* T_NATDIGIT */
      if (sw == True) {
        if (pre_flag0 != 0)
          fprintf(fp, "(");
        const char *ptr;
        for (ptr = CellStr(top); *ptr != '\0'; ptr++) {
          if (*ptr != '_')
            fputc(*ptr, fp);
        }
        if (pre_flag0 != 0)
          fprintf(fp, " /= 0)");
      }
      break;

    case T_BINDIGIT:
    case T_WIDTH_BINDIGIT:
    case T_OCTDIGIT:
    case T_WIDTH_OCTDIGIT:
    case T_DECDIGIT:
    case T_WIDTH_DECDIGIT:
    case T_HEXDIGIT:
    case T_WIDTH_HEXDIGIT:
      if (sw == True)
        fprintfLiteral(fp, top, pre_flag0);
      break;

    case T_PARAMETER_BINDIGIT: /* T_PARAMETER_BINDIGIT */
    case T_PARAMETER_OCTDIGIT: /* T_PARAMETER_OCTDIGIT */
    case T_PARAMETER_DECDIGIT: /* T_PARAMETER_DECDIGIT */
    case T_PARAMETER_HEXDIGIT: /* T_PARAMETER_HEXDIGIT */
      break;

    case T_GENERIC_BINDIGIT: /* T_GENERIC_BINDIGIT */
    case T_GENERIC_OCTDIGIT: /* T_GENERIC_OCTDIGIT */
    case T_GENERIC_DECDIGIT: /* T_GENERIC_DECDIGIT */
    case T_GENERIC_HEXDIGIT: /* T_GENERIC_HEXDIGIT */
      break;

    case N_FUNCTION_CALL: /* N_FUNCTION_CALL info0=list */
      if (sw == True) {
        if (pre_flag0 != 0)
          fprintf(fp, "(");
        fprintf(fp, "%s(", CellStr(top));
      }
      *flag0 = 0; /* expression:arithmetic */
      fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                  flag1, flag2, flag3, flag4, flag5); // list
      if (sw == True) {
        fprintf(fp, ")");
        if (pre_flag0 != 0)
          fprintf(fp, " = '1')");
      }
      break;

    case N_COPY_SIGNAL: /* N_COPY_SIGNAL info0=copy times, info1=expression */
      if (sw == True) {
        int count;
        TCELLPNT value = CellInfo1(top);

        if (pre_flag0 != 0)
          fprintf(fp, "((or ");
        *flag0 = 0; /* expression:arithmetic */
        if (isScalarReplication(value) == True) {
          fprintf(fp, "(");
          if (EvalExpValue(CellInfo0(top), &count) == True && count >= 0)
            fprintf(fp, "%d", count - 1);
          else {
            fprintf(fp, "(");
            fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                        flag1, flag2, flag3, flag4, flag5); // times
            fprintf(fp, ")-1");
          }
          fprintf(fp, " downto 0 => ");
          fprintfVHDL(fp, sw, value, signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5);
        } else if (useReplicationHelper(top) == False) {
          EvalExpValue(CellInfo0(top), &count);
          fprintf(fp, "(");
          for (; count > 0; count--) {
            fprintfVHDL(fp, sw, value, signal, com, cmp, indent, flag0,
                        flag1, flag2, flag3, flag4, flag5);
            if (count > 1)
              fprintf(fp, " & ");
          }
        } else {
          fprintf(fp, "\\v2v.replicate\\(");
          if (EvalExpValue(CellInfo0(top), &count) == True)
            fprintf(fp, "%d", count);
          else
            fprintfVHDL(fp, sw, CellInfo0(top), signal, com, cmp, indent, flag0,
                        flag1, flag2, flag3, flag4, flag5); // times
          fprintf(fp, ", ");
          fprintfVHDL(fp, sw, value, signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5);
        }
        fprintf(fp, ")");
        if (pre_flag0 != 0)
          fprintf(fp, ") = '1')");
      }
      break;

    case N_SIGNAL_WIDTH: /* N_SIGNAL_WIDTH info0=width */
      if (sw == True) {
        if (pre_flag0 != 0)
          fprintf(fp, "(");
        SIGLIST *sigptr = SearchSignal(signal, CellStr(top));
        if (*flag4 == 1 && sigptr != NULLSIG && SigRefer(sigptr) == True)
          fprintf(fp, "%s%s", CellStr(top), REFOUTSIG_SUFFIX);
        else
          fprintfSigName(fp, CellStr(top), pre_flag3);
      }

      if (sw == True) {
        TCELLPNT range;
        *flag0 = 0; /* expression:arithmetic */
        for (range = CellInfo0(top); range != NULLCELL; range = NextCell(range)) {
          Boolean convert = CellInfo1(range) == NULLCELL &&
                            (isVectorAddress(CellInfo0(range), ModulePorts) == True ||
                             isVectorAddress(CellInfo0(range), ModuleBody) == True)
                            ? True : False;
          fprintf(fp, convert == True ? "(to_integer(unsigned(" : "(");
          fprintfVHDL(fp, sw, range, signal, com, cmp, indent, flag0,
                      flag1, flag2, flag3, flag4, flag5);
          fprintf(fp, convert == True ? ")))" : ")");
        }
      }
      if (sw == True) {
        if (pre_flag0 != 0)
          fprintf(fp, " = '1')");
      }
      break;

    case T_ID:
    case T_SENTENCE:
    case N_SIGNAL: /* N_SIGNAL */
      if (sw == True) {
        TCELLPNT owner = NULLCELL;
        TCELLPNT value = CellType(top) == N_SIGNAL
                         ? packageMember(CellStr(top), &owner) : NULLCELL;
        if (value != NULLCELL) {
          TCELLPNT saved = PackageOwner;
          if (PackageDepth >= 128) {
            fprintfError("Circular or excessively nested package constant.", CellLine(top));
            break;
          }
          PackageOwner = owner;
          PackageDepth++;
          fprintf(fp, "(");
          fprintfVHDL(fp, sw, value, NULLSIG, com, cmp, indent, flag0, flag1,
                      flag2, flag3, flag4, flag5);
          fprintf(fp, ")");
          PackageDepth--;
          PackageOwner = saved;
          break;
        }
        if (pre_flag0 != 0)
          fprintf(fp, "(");

        {
          SIGLIST *sigptr = SearchSignal(signal, CellStr(top));
          if (*flag4 == 1 && sigptr != NULLSIG && SigRefer(sigptr) == True)
            fprintf(fp, "%s%s", CellStr(top), REFOUTSIG_SUFFIX);
          else
            fprintfSigName(fp, CellStr(top), pre_flag3);
        }

        if (pre_flag0 != 0)
          fprintf(fp, " = '1')");
      }
      break;

    case N_CONCATENATION: /* N_CONCATENATION info0=list */
    {
      TCELLPNT ptr;
      if (sw == True) {
        if (pre_flag0 != 0)
          fprintf(fp, "(");
        fprintf(fp, "(");
      }
      for (ptr = CellInfo0(top); ptr != NULLCELL; ptr = NextCell(ptr)) {
        /* N_EXPRESSION_LIST info0=expression */
        *flag0 = 0; /* expression:arithmetic */
        fprintfVHDL(fp, sw, CellInfo0(ptr), signal, com, cmp, indent, flag0,
                    flag1, flag2, flag3, flag4, flag5); // expression
        if (sw == True && NextCell(ptr) != NULLCELL)
          fprintf(fp, " & ");
      }
      if (sw == True) {
        fprintf(fp, ")");
        if (pre_flag0 != 0)
          fprintf(fp, " = '1')");
      }
    } break;

    case N_NULL:
      if (sw == True) {
        fprintfComment(fp, com, CellLine(top) - 1, indent); // print remaining comments
        fprintfTab(fp, indent);
        fprintf(fp, "null;");
        if (fprintfComment(fp, com, CellLine(top), indent) == False)
          fprintf(fp, "\n");
      }
      break;

    default:
      if (sw == True)
        fprintf(stderr, "INTERNAL ERROR: fprintfVHDL(): unknown node %d\n",
                CellType(top));
    }

    *flag0 = pre_flag0;
  }

  //////////////////////////////////////////////////////////////////////
  // PASS2(re-order lines) functions
  //////////////////////////////////////////////////////////////////////

  // make new line list
  // return: Top of line list
  LINELIST *MakeNewLineList(void) {
    register LINELIST *retval;
    retval = (LINELIST *)malloc(sizeof(LINELIST));
    if (retval == (LINELIST *)NULL) {
      fprintf(stderr, "INTERNAL ERROR: malloc failure in MakeNewLineList()\n");
      exit(EXIT_FAILURE);
    }
    NextLine(retval) = (LINELIST *)NULL;
    LineStr(retval) = NULLSTR;
    return (retval);
  }

  // free line list
  // parameter:
  // top: top of line list
  void FreeLineList(LINELIST * top) {
    register LINELIST *ptr, *nextptr;
    if (top == (LINELIST *)NULL)
      return;
    for (ptr = top; ptr != (LINELIST *)NULL; ptr = nextptr) {
      nextptr = NextLine(ptr);
      if (LineStr(ptr) != NULLSTR)
        free(LineStr(ptr));
      free(ptr);
    }
  }

  // append new line to line list
  // parameter:
  // ptr:  last cell of line list
  // line: line string
  // typ:  line region code
  static LINELIST *RegisterLine(LINELIST * ptr, char *line, char typ) {
    LineStr(ptr) = (char *)malloc(strlen(line) + 1);
    if (LineStr(ptr) == NULLSTR) {
      fprintf(stderr, "INTERNAL ERROR: malloc failure in RegisterLine()\n");
      exit(EXIT_FAILURE);
    }
    strcpy(LineStr(ptr), line);
    LineType(ptr) = typ;
    LinePrn(ptr) = False;
    NextLine(ptr) = MakeNewLineList();
    return (NextLine(ptr));
  }

  // erase the last semicolon in the given string
  // parameter:
  // buf: string
  static void eraseSemicolon(char *buf) {
    register char *ptr;
    if (buf == NULLSTR)
      return;
    for (ptr = buf; *ptr != '\0' && *ptr != ';'; ptr++)
      ;
    if (*ptr == ';')
      *ptr = ' ';
  }

  // check if the last charactor of the given string is ';' or not
  // parameter:
  // buf:    string
  // return: True, if it is ';'
  static Boolean containSemicolon(char *buf) {
    register char *ptr;
    if (buf == NULLSTR)
      return (False);
    for (ptr = buf; *ptr != '\0' && *ptr != ';'; ptr++) {
      if (*ptr == '-' && *(ptr + 1) == '-')
        break;
    }
    if (*ptr == ';')
      return (True);
    return (False);
  }

  // check if the given line is the last I/O definition or not.
  // parameter:
  // pos:    line
  // return: True, if it is the last I/O definition.
  static Boolean isLastIOdef(LINELIST * pos) {
    register LINELIST *ptr;
    if (pos == (LINELIST *)NULL || NextLine(pos) == (LINELIST *)NULL)
      return (True);
    for (ptr = NextLine(pos); NextLine(ptr) != (LINELIST *)NULL;
         ptr = NextLine(ptr)) {
      if (LinePrn(ptr) == True)
        continue;
      else if (LineType(ptr) == REGION_HEAD)
        return (True);
      else if (LineType(ptr) == REGION_IO &&
               containSemicolon(LineStr(ptr)) == True)
        return (False);
    }
    return (True);
  }

  // write lines
  // parameter:
  // fp:  output file pointer
  // top: top of line list
  // typ: region (type) of lines to be printed. (Lines whose
  //region is other than 'typ' will not be printed)
  // return: False, if no line is printed
  Boolean fprintfLine(FILE * fp, LINELIST * top, char typ) {
    register LINELIST *ptr;
    register Boolean retval;
    if (top == (LINELIST *)NULL)
      return (False);
    for (ptr = top, retval = False; NextLine(ptr) != (LINELIST *)NULL;
         ptr = NextLine(ptr)) {
      if (LinePrn(ptr) == True)
        continue;
      else if (typ == REGION_HEAD) { // print while REGION_HEAD continues
        if (LineType(ptr) != REGION_HEAD)
          return (retval);
        fprintf(fp, "%s", LineStr(ptr));
        LinePrn(ptr) = True;
        retval = True;
      } else { // print until REGION_HEAD comes
        if (LineType(ptr) == REGION_HEAD)
          return (retval);
        else if (LineType(ptr) != typ)
          continue;
        else {
          if (LineType(ptr) == REGION_IO && isLastIOdef(ptr) == True)
            eraseSemicolon(LineStr(ptr));

          fprintf(fp, "%s", LineStr(ptr));
          LinePrn(ptr) = True;
          retval = True;
        }
      }
    }
    return (retval);
  }

  // Copy the ordered VHDL, retaining at most one consecutive blank line.
  static Boolean copyVHDL(FILE *src, FILE *dest, char **linebuf, size_t *linecap) {
    Boolean previous_blank = False;
    ssize_t length;

    while ((length = getline(linebuf, linecap, src)) != -1) {
      const unsigned char *ptr = (const unsigned char *)*linebuf;
      const unsigned char *end = ptr + length;
      Boolean blank;

      while (ptr != end && isspace(*ptr))
        ptr++;
      blank = (ptr == end) ? True : False;

      if (blank == False || previous_blank == False) {
        if (fwrite(*linebuf, 1, length, dest) != (size_t)length)
          return (False);
      }
      previous_blank = blank;
    }

    return (feof(src) && !ferror(src) ? True : False);
  }

  // Let Icarus resolve macros and includes for the chosen configuration.
  static FILE *preprocessVerilog(const char *filename, int count, char *options[]) {
    FILE *stream = tmpfile();
    char *args[count + 9];
    char *localname = NULLSTR;
    pid_t child, waited;
    int status, i;

    if (stream == (FILE *)NULL)
      return (NULL);
    if (*filename == '-') {
      localname = (char *)malloc(strlen(filename) + 3);
      if (localname == NULLSTR) {
        fclose(stream);
        return (NULL);
      }
      sprintf(localname, "./%s", filename);
    }

    args[0] = "iverilog";
    args[1] = "-E";
    args[2] = "-g2012";
    args[3] = "-grelative-include";
    args[4] = "-o";
    args[5] = "-";
    for (i = 0; i < count; i++)
      args[6 + i] = options[i];
    args[6 + count] = localname == NULLSTR ? (char *)filename : localname;
    args[7 + count] = NULLSTR;

    child = fork();
    if (child == 0) {
      if (dup2(fileno(stream), STDOUT_FILENO) == -1)
        _exit(126);
      execvp(args[0], args);
      _exit(127);
    }
    free(localname);
    if (child < 0) {
      fclose(stream);
      return (NULL);
    }

    do {
      waited = waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0 ||
        fseek(stream, 0, SEEK_SET) != 0) {
      fclose(stream);
      return (NULL);
    }
    return (stream);
  }

  //////////////////////////////////////////////////////////////////////
  // Main
  //////////////////////////////////////////////////////////////////////

  int main(int argc, char *argv[]) {
    int status = EXIT_SUCCESS;
    int argctr, first = 1, option_count = 0;
    Boolean preprocess = False;

    fprintf(stderr, "%s\n", TITLE);

    if (argc > 1 && !strcmp(argv[1], "--preprocess")) {
      preprocess = True;
      first++;
      while (first < argc &&
             (!strncmp(argv[first], "-I", 2) || !strncmp(argv[first], "-D", 2))) {
        if (argv[first][2] == '\0') {
          if (first + 1 == argc) {
            first = argc;
            break;
          }
          first++;
        }
        first++;
      }
      option_count = first - 2;
    }
    if (first < argc && !strcmp(argv[first], "--"))
      first++;
    if (first >= argc) {
      fprintf(stderr, "usage: verilog2vhdl [--preprocess [-Idir] [-Dname=value]] inputfile ...\n");
      #ifdef WINDOWS
      getchar();
      #endif
      return (EXIT_FAILURE);
    }

    for (argctr = first; argctr < argc; argctr++) {
      FILE *fptmp = (FILE *)NULL, *fpout;
      LINELIST *lastline;
      char *outfname, *basename, *extension;
      char *linebuf = NULLSTR;
      size_t linecap = 0;
      char linetype = REGION_HEAD;
      struct stat input, output;
      int flag0 = 0, flag2 = 0, flag4 = 0, flag5 = 0;
      TCELLPNT flag1 = NULLCELL;
      char *flag3 = NULLSTR;

      if ((yyin = fopen(argv[argctr], "rt")) == (FILE *)NULL) {
        fprintf(stderr, "Can not open input file %s\n", argv[argctr]);
        status = EXIT_FAILURE;
        continue;
      }

      outfname = (char *)malloc(strlen(argv[argctr]) + sizeof(".vhd"));
      if (outfname == NULLSTR) {
        fprintf(stderr, "Can not allocate output file name\n");
        fclose(yyin);
        return (EXIT_FAILURE);
      }
      strcpy(outfname, argv[argctr]);
      basename = strrchr(outfname, '/');
      basename = basename == NULLSTR ? outfname : basename + 1;
      #ifdef WINDOWS
      extension = strrchr(basename, '\\');
      if (extension != NULLSTR)
        basename = extension + 1;
      #endif
      extension = strrchr(basename, '.');
      if (extension != NULLSTR && extension != basename)
        *extension = '\0';
      strcat(outfname, ".vhd");

      if (fstat(fileno(yyin), &input) != 0) {
        fprintf(stderr, "Can not inspect input file %s\n", argv[argctr]);
        status = EXIT_FAILURE;
        fclose(yyin);
        free(outfname);
        continue;
      }

      if (preprocess == True) {
        FILE *processed = preprocessVerilog(argv[argctr], option_count, argv + 2);
        fclose(yyin);
        if (processed == (FILE *)NULL) {
          fprintf(stderr, "Can not preprocess %s with iverilog\n", argv[argctr]);
          status = EXIT_FAILURE;
          free(outfname);
          continue;
        }
        yyin = processed;
      }

      // init data structure
      ParseTreeTop = NULLCELL;
      ParseError = False;
      range_parameter = NULLCELL;

      SigListTop = MakeNewSigList();
      ComponentListTop = MakeNewComponentList();
      CommentListTop = MakeNewCommentList();
      LineListTop = MakeNewLineList();
      lastline = LineListTop;

      fprintf(stderr, "\nInput file: %s\n", argv[argctr]);

      yylexlinenum = 1;
      yyrestart(yyin);
      if (yyparse() != 0 || ferror(yyin) || ParseError == True) {
        status = EXIT_FAILURE;
        goto release;
      }

      if ((fptmp = tmpfile()) == (FILE *)NULL) {
        fprintf(stderr, "Can not create temporary file\n");
        status = EXIT_FAILURE;
        goto release;
      }

      SysidA = 0;
      SysidC = 0;
      SysidJ = 0;
      SysidG = 0;
      SysidP = 0;

      {
        TCELLPNT unit;
        Boolean has_module = False;
        HasPackages = False;
        for (unit = ParseTreeTop; unit != NULLCELL; unit = NextCell(unit)) {
          if (CellType(unit) == T_PACKAGE)
            HasPackages = True;
          else if (CellType(unit) == T_MODULE)
            has_module = True;
        }
        if (HasPackages == True && has_module == False) {
          fprintf(stderr, "Supply the package and a module in the same input.\n");
          status = EXIT_FAILURE;
          goto release;
        }
      }

      // PASS1: generate code
      fprintfVHDL(fptmp, True, ParseTreeTop, NULLSIG, CommentListTop, NULLCMP,
                  0, &flag0, &flag1, &flag2, &flag3, &flag4, &flag5);
      if (ParseError == True) {
        status = EXIT_FAILURE;
        goto release;
      }
      if (fflush(fptmp) != 0 || ferror(fptmp) ||
          fseek(fptmp, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Can not prepare temporary translation of %s\n",
                argv[argctr]);
        status = EXIT_FAILURE;
        goto release;
      }

      // PASS2: sort lines
      while (getline(&linebuf, &linecap, fptmp) != -1) {
        if (linebuf[0] != '\0' && !strcmp(linebuf + 1, REGION_MARK))
          linetype = linebuf[0];
        else
          lastline = RegisterLine(lastline, linebuf, linetype);
      }
      if (ferror(fptmp) || !feof(fptmp)) {
        fprintf(stderr, "Can not read temporary translation of %s\n",
                argv[argctr]);
        status = EXIT_FAILURE;
        goto release;
      }

      // Reuse the temporary file for the ordered output.
      if (fseek(fptmp, 0, SEEK_SET) != 0 || ftruncate(fileno(fptmp), 0) != 0) {
        fprintf(stderr, "Can not reset temporary translation of %s\n",
                argv[argctr]);
        status = EXIT_FAILURE;
        goto release;
      }

      fprintf(fptmp, "-- Converted from %s\n", argv[argctr]);
      fprintf(fptmp, "-- by %s\n", TITLE);

      while (fprintfLine(fptmp, LineListTop, REGION_HEAD) == True) {
        fprintfLine(fptmp, LineListTop, REGION_IO);  // I/O declaration
        fprintfLine(fptmp, LineListTop, REGION_SEP); // separators
        fprintfLine(fptmp, LineListTop, REGION_DEF); // definitions
        fprintf(fptmp, "begin\n");
        fprintfLine(fptmp, LineListTop, REGION_BODY); // body
      }

      fprintfComment(fptmp, CommentListTop, INT_MAX, 0);

      if (fflush(fptmp) != 0 || ferror(fptmp) ||
          fseek(fptmp, 0, SEEK_SET) != 0) {
        fprintf(stderr, "Can not prepare ordered translation of %s\n",
                argv[argctr]);
        status = EXIT_FAILURE;
        goto release;
      }

      // Check the opened output before truncating, including aliases of input.
      if ((fpout = fopen(outfname, "a")) == (FILE *)NULL) {
        fprintf(stderr, "Can not open output file %s\n", outfname);
        status = EXIT_FAILURE;
        goto release;
      }
      if (fstat(fileno(fpout), &output) != 0 ||
          (input.st_dev == output.st_dev && input.st_ino == output.st_ino) ||
          ftruncate(fileno(fpout), 0) != 0) {
        fprintf(stderr, "Can not overwrite output file %s\n", outfname);
        status = EXIT_FAILURE;
        fclose(fpout);
        goto release;
      }

      if (copyVHDL(fptmp, fpout, &linebuf, &linecap) == False) {
        fprintf(stderr, "Can not copy translation to %s\n", outfname);
        status = EXIT_FAILURE;
      }
      if (fclose(fpout) != 0) {
        fprintf(stderr, "Can not write output file %s\n", outfname);
        status = EXIT_FAILURE;
      }

    release:
      if (fptmp != (FILE *)NULL)
        fclose(fptmp);
      free(linebuf);
      fclose(yyin);
      free(outfname);
      FreeTree(ParseTreeTop);
      FreeSigList(SigListTop);
      FreeComponentList(ComponentListTop);
      FreeCommentList(CommentListTop);
      FreeLineList(LineListTop);
    }

    fprintf(stderr, "Complete.\n");
    #ifdef WINDOWS
    getchar();
    #endif

    return (status);
  }
// end of file
