// --------------------------------------------------
//   Project: ProX Programming Language (ProXPL)
//   Author:  ProgrammerKR
//   Created: 2025-12-16
//   Copyright © 2025. ProXentix India Pvt. Ltd.  All rights reserved.

#include "parser.h"
#include "memory.h"
#include "../include/object.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// AST allocation is GC-accounted to the global VM (see gc.h ownership rules).
extern VM vm;

// Forward declarations of parsing functions
static Stmt *declaration(Parser *p);
static Stmt *statement(Parser *p);
static Stmt *funcDecl(Parser *p, const char *kind, bool isAsync, AccessLevel access, bool isStatic, bool isAbstract, Expr *contextCondition);
static Stmt *classDecl(Parser *p);
static Stmt *interfaceDecl(Parser *p);
static Stmt *traitDecl(Parser *p);
static Stmt *typeAliasDecl(Parser *p);
static Stmt *varDecl(Parser *p);
static Stmt *intentDecl(Parser *p);
static Stmt *resolverDecl(Parser *p);
static Stmt *resilientStmt(Parser *p);
static Stmt *deferStatement(Parser *p);
static Stmt *contextDecl(Parser *p); 
static Stmt *layerDecl(Parser *p);
static Stmt *actorDecl(Parser *p);
static Stmt *receiveStmt(Parser *p);
static Stmt *enumDecl(Parser *p);
static Stmt *matchStmt(Parser *p);

static Stmt *policyDecl(Parser *p);
static Stmt *nodeDecl(Parser *p); // Forward
static Stmt *distributedDecl(Parser *p); // Forward
static Stmt *modelDecl(Parser *p); // Forward
static Stmt *quantumStmt(Parser *p); // Forward
static Stmt *gpuStmt(Parser *p); // Forward

static Stmt *verifyStmt(Parser *p); // Forward
static Stmt *tensorDecl(Parser *p); // Forward
static Stmt *activateStmt(Parser *p); // Forward

// UI Forward Declarations
static Stmt *uiAppDecl(Parser *p);
static Stmt *uiWindowDecl(Parser *p);
static Stmt *uiComponentDecl(Parser *p);
static Stmt *uiStateDecl(Parser *p);
static Stmt *uiActionDecl(Parser *p);

static Stmt *useDecl(Parser *p);
static Stmt *forStmt(Parser *p);
static Stmt *ifStmt(Parser *p);
static Stmt *whileStmt(Parser *p);
static Stmt *switchStmt(Parser *p);
static Stmt *tryStmt(Parser *p);
static Stmt *returnStmt(Parser *p);
static Stmt *throwStmt(Parser *p);
static Stmt *breakStmt(Parser *p);
static Stmt *continueStmt(Parser *p);
static Stmt *printStmt(Parser *p);
static Stmt *exprStmt(Parser *p);
static StmtList *block(Parser *p);

static Expr *expression(Parser *p);
static Expr *assignment(Parser *p);
static Expr *actorMessaging(Parser *p);
static Expr *ternary(Parser *p);
static Expr *coalesce(Parser *p);
static StmtList *applyDefaultParams(Parser *p, StringList *names, ExprList *defaults, StmtList *body, int line, const char *variadicName);
static Expr *buildRangeExpr(Expr *lo, Expr *hi, bool inclusive, int line);
static Expr *orExpr(Parser *p);
static Expr *andExpr(Parser *p);
static Expr *bitwiseOr(Parser *p);
static Expr *bitwiseXor(Parser *p);
static Expr *bitwiseAnd(Parser *p);
static Expr *equality(Parser *p);
static Expr *comparison(Parser *p);
static Expr *bitwiseShift(Parser *p);
static Expr *term(Parser *p);
static Expr *factor(Parser *p);
static Expr *unary(Parser *p);
static Expr *call(Parser *p);
static Expr *primary(Parser *p);

// Helper functions
static bool isAtEnd(Parser *p);
static Token peek(Parser *p);
static Token peekNext(Parser *p);
static Token previous(Parser *p);
static Token advance(Parser *p);
static bool check(Parser *p, PxTokenType type);
static bool match(Parser *p, int count, ...);
static Token consume(Parser *p, PxTokenType type, const char *message);

// Tensor literal detection helpers
static bool isTensorCandidate(ExprList *elements);
static bool isValidTensorDimensions(ExprList *elements, int *outDims, int *outDimCount);
// static int getTensorElementCount(ExprList *elements);


// === Initialization ===

void initParser(Parser *parser, Token *tokens, int count, const char *source) {
  parser->tokens = tokens;
  parser->count = count;
  parser->current = 0;
  parser->panicMode = false;
  parser->hadError = false;
  parser->uiEnabled = false;
  parser->source = source;
  parser->depth = 0;
}

// Maximum recursive-descent depth (nested groups, unary chains,
// ** chains, blocks). Deeper input is a clean parse error:
// "Too much nesting". Generous for real programs (this parser
// spends a few hundred bytes of C stack per level, so at 1000
// levels we stay far inside any normal stack) while refusing
// the adversarial 100k-nesting inputs that segfaulted before.
#define MAX_PARSE_DEPTH 1000

static bool enterDepth(Parser *p) {
  if (p->depth >= MAX_PARSE_DEPTH) {
    parserError(p, "Too much nesting.");
    return false;
  }
  p->depth++;
  return true;
}

static void printErrorContext(const char* source, int line, int column) {
    // Find line start
    const char* lineStart = source;
    int currentLine = 1;
    while (currentLine < line && *lineStart != '\0') {
        if (*lineStart == '\n') currentLine++;
        lineStart++;
    }
    
    // Find line end
    const char* lineEnd = lineStart;
    while (*lineEnd != '\0' && *lineEnd != '\n') {
        lineEnd++;
    }
    
    // Print line
    int len = (int)(lineEnd - lineStart);
    fprintf(stderr, "%.*s\n", len, lineStart);
    
    // Print caret
    for(int i = 1; i < column; i++) fprintf(stderr, " ");
    fprintf(stderr, "^\n");
}

void parserError(Parser *parser, const char *message) {
  if (parser->panicMode) return;
  parser->panicMode = true;
  parser->hadError = true;
  Token token = peek(parser);
  fprintf(stderr, "ParseError: %s at line %d, column %d\n", message, token.line, token.column);
  
  if (parser->source) {
      printErrorContext(parser->source, token.line, token.column);
  }
}

static void synchronize(Parser *p) {
  p->panicMode = false;

  advance(p);

  while (!isAtEnd(p)) {

    if (previous(p).type == TOKEN_SEMICOLON) return;

    switch (peek(p).type) {
      case TOKEN_RIGHT_BRACE:
      case TOKEN_CLASS:
      case TOKEN_FUNC:
      case TOKEN_CONST:
      case TOKEN_LET:
      case TOKEN_VAR:
      case TOKEN_FOR:
      case TOKEN_IF:
      case TOKEN_WHILE:
      case TOKEN_PRINT:
      case TOKEN_RETURN:
      case TOKEN_SWITCH:
      case TOKEN_TRY:
      case TOKEN_ASYNC: // Assuming this is also a sync point
        return;

      default:
        ;
    }

    advance(p);
  }
}

// === Helper Functions ===

static bool isAtEnd(Parser *p) { return peek(p).type == TOKEN_EOF; }

static Token peek(Parser *p) {
    if (p->current >= p->count) return p->tokens[p->count - 1];
    return p->tokens[p->current];
}

static Token peekNext(Parser *p) {
    if (isAtEnd(p) || p->current + 1 >= p->count) return peek(p);
    return p->tokens[p->current + 1];
}

static Token previous(Parser *p) {
    if (p->current <= 0) return p->tokens[0];
    return p->tokens[p->current - 1];
}

static Token advance(Parser *p) {
  if (!isAtEnd(p))
    p->current++;
  return previous(p);
}

// UI tag tokens (P, H1, Button, ...) double as ordinary
// identifiers outside UI declarations: the scanner emits
// TOKEN_UI_P for a bare `P` in every file, so a class or
// variable named `P` must not be rejected for that alone.
static bool isNameTokenType(PxTokenType type) {
  switch (type) {
    case TOKEN_IDENTIFIER:
    case TOKEN_UI_APP: case TOKEN_UI_WINDOW: case TOKEN_UI_CONTAINER:
    case TOKEN_UI_BUTTON: case TOKEN_UI_TEXT: case TOKEN_UI_INPUT:
    case TOKEN_UI_IMAGE: case TOKEN_UI_LINK: case TOKEN_UI_LIST:
    case TOKEN_UI_ITEM: case TOKEN_UI_NAV: case TOKEN_UI_HEADER:
    case TOKEN_UI_FOOTER: case TOKEN_UI_H1: case TOKEN_UI_H2:
    case TOKEN_UI_H3: case TOKEN_UI_P: case TOKEN_UI_MAIN:
    case TOKEN_UI_ASIDE: case TOKEN_UI_SECTION: case TOKEN_UI_TABLE:
    case TOKEN_UI_THEAD: case TOKEN_UI_TBODY: case TOKEN_UI_TR:
    case TOKEN_UI_TH: case TOKEN_UI_TD: case TOKEN_UI_VIDEO:
    case TOKEN_UI_AUDIO: case TOKEN_UI_CANVAS: case TOKEN_UI_PRE:
    case TOKEN_UI_CODE: case TOKEN_UI_ICON: case TOKEN_UI_FORM:
    case TOKEN_UI_LABEL: case TOKEN_UI_SELECT: case TOKEN_UI_OPTION:
    case TOKEN_UI_STATE: case TOKEN_UI_ACTION: case TOKEN_UI_STYLE:
      return true;
    default:
      return false;
  }
}

static bool check(Parser *p, PxTokenType type) {
  if (isAtEnd(p))
    return false;
  if (type == TOKEN_IDENTIFIER && !p->uiEnabled && isNameTokenType(peek(p).type))
    return true;
  return peek(p).type == type;
}

static bool match(Parser *p, int count, ...) {
  va_list args;
  va_start(args, count);

  for (int i = 0; i < count; i++) {
    PxTokenType type = va_arg(args, PxTokenType);
    if (check(p, type)) {
      advance(p);
      va_end(args);
      return true;
    }
  }

  va_end(args);
  return false;
}

static Token consume(Parser *p, PxTokenType type, const char *message) {
  if (check(p, type)) {
    Token token = advance(p);
    if (type == TOKEN_IDENTIFIER && token.type != TOKEN_IDENTIFIER) {
      /* UI tag consumed as a name: normalize its type in the
         token stream so all downstream name handling sees a
         plain identifier. */
      if (p->current > 0) p->tokens[p->current - 1].type = TOKEN_IDENTIFIER;
      token.type = TOKEN_IDENTIFIER;
    }
    return token;
  }
  parserError(p, message);
  return peek(p); // Return current token on error
}


// Helper to extract token value as string
static char *tokenToString(Token token) {
  int len = token.length;
  char *str = (char *)malloc(len + 1);
  if (!str) { fprintf(stderr, "Fatal: OOM in tokenToString\n"); exit(1); }
  memcpy(str, token.start, len);
  str[len] = '\0';
  return str;
}

// === Tensor Literal Detection Helpers ===

// Check if all elements in list are numbers (1D tensor)
// or all are lists (potential multi-dimensional tensor)
static bool isTensorCandidate(ExprList *elements) {
    if (!elements || elements->count == 0) return false;
    
    // Check if all elements are numbers (1D tensor)
    bool allNumbers = true;
    bool allLists = true;
    
    for (int i = 0; i < elements->count; i++) {
        Expr *elem = elements->items[i];
        if (!elem) return false;
        if (elem->type == EXPR_LITERAL && IS_NUMBER(elem->as.literal.value)) {
            allLists = false;
        } else if (elem->type == EXPR_LIST) {
            allNumbers = false;
        } else {
            // Neither number nor list - not a tensor
            return false;
        }
    }
    
    return allNumbers || allLists;
}

// Recursively validate tensor dimensions and extract shape
// Returns true if valid, false otherwise
// Fills outDims with shape and outDimCount with number of dimensions
static bool isValidTensorDimensions(ExprList *elements, int *outDims, int *outDimCount) {
    if (!elements || elements->count == 0) return false;
    
    // Base case: All elements are numbers (1D tensor)
    if (elements->items[0]->type == EXPR_LITERAL && 
        IS_NUMBER(elements->items[0]->as.literal.value)) {
        for (int i = 0; i < elements->count; i++) {
            if (elements->items[i]->type != EXPR_LITERAL || 
                !IS_NUMBER(elements->items[i]->as.literal.value)) {
                return false;  // Mixed types
            }
        }
        outDims[0] = elements->count;
        *outDimCount = 1;
        return true;
    }
    
    // Recursive case: All elements are lists (multi-dimensional tensor)
    if (elements->items[0]->type == EXPR_LIST) {
        int firstSubDims[16];
        int firstSubDimCount = 0;
        
        // Validate first sub-list
        if (!isValidTensorDimensions(elements->items[0]->as.list.elements, 
                                    firstSubDims, &firstSubDimCount)) {
            return false;
        }
        
        // Check all other sub-lists have the same shape
        for (int i = 1; i < elements->count; i++) {
            if (elements->items[i]->type != EXPR_LIST) {
                return false;  // Mixed types
            }
            
            int subDims[16];
            int subDimCount = 0;
            if (!isValidTensorDimensions(elements->items[i]->as.list.elements, 
                                        subDims, &subDimCount)) {
                return false;
            }
            
            // Check dimensions match
            if (subDimCount != firstSubDimCount) return false;
            for (int j = 0; j < subDimCount; j++) {
                if (subDims[j] != firstSubDims[j]) return false;
            }
        }
        
        // Prevent writing past fixed 16-element dimension buffers
        if (firstSubDimCount >= 16) return false;
        
        // Build output dimensions: [current_count, sub_dims...]
        outDims[0] = elements->count;
        for (int i = 0; i < firstSubDimCount; i++) {
            outDims[i + 1] = firstSubDims[i];
        }
        *outDimCount = firstSubDimCount + 1;
        return true;
    }
    
    return false;
}

// Count total number of numeric elements in a potentially nested list
/*
static int getTensorElementCount(ExprList *elements) {
    if (!elements) return 0;
    
    int count = 0;
    for (int i = 0; i < elements->count; i++) {
        Expr *elem = elements->items[i];
        if (elem->type == EXPR_LITERAL && IS_NUMBER(elem->as.literal.value)) {
            count++;
        } else if (elem->type == EXPR_LIST) {
            count += getTensorElementCount(elem->as.list.elements);
        }
    }
    return count;
}
*/

// === Main Parse Function ===

StmtList *parse(Parser *parser) {
  StmtList *statements = createStmtList();

  while (!isAtEnd(parser)) {
    int prevCurrent = parser->current;
    Stmt *decl = declaration(parser);
    if (parser->panicMode) {
      // Error recovery: drop the partial declaration, but free it
      // first — discarding it unfreed leaked ~130-230 bytes per
      // malformed file (backlog #3).
      freeStmt(decl);
      synchronize(parser);
    } else if (decl) {
      appendStmt(statements, decl);
    }
    if (parser->current == prevCurrent && !isAtEnd(parser)) {
      advance(parser);
    }
  }

  return statements;
}


// === Declarations ===

static bool isIdentLikeKeyword(PxTokenType type) {
  switch (type) {
    case TOKEN_CLASS:
    case TOKEN_THIS:
    case TOKEN_SUPER:
    case TOKEN_TRUE:
    case TOKEN_FALSE:
    case TOKEN_NULL:
    case TOKEN_OR:
    case TOKEN_AND:
    case TOKEN_LET:
    case TOKEN_VAR:
    case TOKEN_CONST:
    case TOKEN_IF:
    case TOKEN_ELSE:
    case TOKEN_WHILE:
    case TOKEN_FOR:
    case TOKEN_BREAK:
    case TOKEN_CONTINUE:
    case TOKEN_RETURN:
    case TOKEN_FUNC:
    case TOKEN_PRINT:
    case TOKEN_USE:
    case TOKEN_FROM:
    case TOKEN_AS:
    case TOKEN_IN:
    case TOKEN_IS:
    case TOKEN_NEW:
    case TOKEN_VOID:
    case TOKEN_TYPE_KW:
    case TOKEN_TYPEOF:
    case TOKEN_ASYNC:
    case TOKEN_AWAIT:
    case TOKEN_TRY:
    case TOKEN_CATCH:
    case TOKEN_FINALLY:
    case TOKEN_THROW:
    case TOKEN_SWITCH:
    case TOKEN_CASE:
    case TOKEN_DEFAULT:
    case TOKEN_EXTENDS:
    case TOKEN_DEFER:
      return true;
    default:
      return false;
  }
}

static bool isUiSoftIdent(Parser *p, PxTokenType type) {
  return !p->uiEnabled && (type == TOKEN_UI_CANVAS || type == TOKEN_UI_OPTION);
}

static Stmt *externDecl(Parser *p);

static Stmt *declaration(Parser *p) {
  Expr *contextCondition = NULL;
  
  // Check for Decorators
  if (match(p, 1, TOKEN_AT)) {
      if (match(p, 1, TOKEN_CONTEXT)) {
          consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
          contextCondition = expression(p);
          consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
      } else {
          parserError(p, "Unknown decorator.");
      }
  }

  if (match(p, 1, TOKEN_ASYNC)) {
      if (match(p, 1, TOKEN_FUNC))
          return funcDecl(p, "function", true, ACCESS_PUBLIC, false, false, contextCondition);
      // TODO: Handle async arrow functions if supported later
      parserError(p, "Expect 'func' after 'async'.");
      if (contextCondition) freeExpr(contextCondition);
      return NULL;
  }
  if (match(p, 1, TOKEN_FUNC))
    return funcDecl(p, "function", false, ACCESS_PUBLIC, false, false, contextCondition);
    
  if (contextCondition) {
      parserError(p, "Decorator must precede function declaration.");
      freeExpr(contextCondition);
  }

  if (match(p, 1, TOKEN_CLASS))
    return classDecl(p);
  if (match(p, 1, TOKEN_EXTERN))
    return externDecl(p);
  if (match(p, 1, TOKEN_INTERFACE))
    return interfaceDecl(p);
  if (match(p, 1, TOKEN_TRAIT))
    return traitDecl(p);
  if (match(p, 1, TOKEN_USE))
    return useDecl(p);
  if (match(p, 3, TOKEN_LET, TOKEN_CONST, TOKEN_VAR))
    return varDecl(p);
  if (match(p, 1, TOKEN_ACTOR))
    return actorDecl(p);
  if (match(p, 1, TOKEN_ENUM))
    return enumDecl(p);
  if (match(p, 1, TOKEN_TYPE_KW))
    return typeAliasDecl(p);
  if (match(p, 1, TOKEN_INTENT))
    return intentDecl(p);
  if (match(p, 1, TOKEN_RESOLVER))
    return resolverDecl(p);
  if (match(p, 1, TOKEN_POLICY))
    return policyDecl(p);
  if (match(p, 1, TOKEN_NODE))
    return nodeDecl(p);
  if (match(p, 1, TOKEN_DISTRIBUTED))
    return distributedDecl(p);
  if (match(p, 1, TOKEN_MODEL))
    return modelDecl(p);
  if (match(p, 1, TOKEN_QUANTUM))
    return quantumStmt(p);
  if (match(p, 1, TOKEN_GPU))
    return gpuStmt(p);
  if (match(p, 1, TOKEN_VERIFY))
    return verifyStmt(p);
  if (match(p, 1, TOKEN_TENSOR))
    return tensorDecl(p);
  if (match(p, 1, TOKEN_CONTEXT))
    return contextDecl(p);
  if (match(p, 1, TOKEN_LAYER))
    return layerDecl(p);
    
  // UI Library Specific Declarations (if enabled)
  if (p->uiEnabled) {
      if (match(p, 1, TOKEN_UI_APP)) return uiAppDecl(p);
      if (match(p, 1, TOKEN_UI_WINDOW)) return uiWindowDecl(p);
  }

  return statement(p);
}

// Map a type annotation name to a TypeKind (issue #40). Unknown names
// keep TYPE_UNKNOWN with the name retained: structural type equality
// compares such annotation-only types by name.
static TypeKind annotationTypeKind(const char* name) {
    if (!name) return TYPE_UNKNOWN;
    if (strcmp(name, "int") == 0) return TYPE_INT;
    if (strcmp(name, "float") == 0) return TYPE_FLOAT;
    if (strcmp(name, "string") == 0) return TYPE_STRING;
    if (strcmp(name, "bool") == 0) return TYPE_BOOL;
    if (strcmp(name, "void") == 0) return TYPE_VOID;
    return TYPE_UNKNOWN;
}

// Variadic parameter (`...name`): when the next tokens are
// `...` IDENT, consumes them, records the name in *outVariadic
// (ownership transfers), appends it to the parallel param lists
// (no annotation, no default), and returns true. The variadic
// parameter must be the last one. paramTypes may be NULL (lambda
// parameter lists do not track annotations).
static bool tryParseVariadicParam(Parser *p, StringList *params,
                                  StringList *paramTypes,
                                  ExprList *paramDefaults,
                                  char **outVariadic) {
  if (!match(p, 1, TOKEN_DOT_DOT_DOT)) return false;
  Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect parameter name after '...'.");
  char *nm = tokenToString(nameTok);
  *outVariadic = nm;
  appendString(params, nm);
  if (paramTypes) appendString(paramTypes, "");
  appendExpr(paramDefaults, NULL);
  if (check(p, TOKEN_COMMA)) {
    parserError(p, "Variadic parameter must be the last parameter.");
  }
  return true;
}

static Stmt *operatorDecl(Parser *p, AccessLevel access, bool isStatic, bool isAbstract, Expr *contextCondition) {
  Token opToken = peek(p);
  char opName[64] = "operator";
  int line = opToken.line;

  if (match(p, 1, TOKEN_PLUS)) {
    strcat(opName, "+");
  } else if (match(p, 1, TOKEN_MINUS)) {
    strcat(opName, "-");
  } else if (match(p, 1, TOKEN_STAR)) {
    strcat(opName, "*");
  } else if (match(p, 1, TOKEN_SLASH)) {
    strcat(opName, "/");
  } else if (match(p, 1, TOKEN_PERCENT)) {
    strcat(opName, "%");
  } else if (match(p, 1, TOKEN_AT)) {
    strcat(opName, "@");
  } else if (match(p, 1, TOKEN_EQUAL_EQUAL)) {
    strcat(opName, "==");
  } else if (match(p, 1, TOKEN_BANG_EQUAL)) {
    strcat(opName, "!=");
  } else if (match(p, 1, TOKEN_LESS_EQUAL)) {
    strcat(opName, "<=");
  } else if (match(p, 1, TOKEN_GREATER_EQUAL)) {
    strcat(opName, ">=");
  } else if (match(p, 1, TOKEN_LESS)) {
    strcat(opName, "<");
  } else if (match(p, 1, TOKEN_GREATER)) {
    strcat(opName, ">");
  } else if (match(p, 1, TOKEN_BANG)) {
    strcat(opName, "!");
  } else if (match(p, 1, TOKEN_LEFT_BRACKET)) {
    consume(p, TOKEN_RIGHT_BRACKET, "Expect ']' after '[' in operator overloading.");
    if (match(p, 1, TOKEN_EQUAL)) {
      strcat(opName, "[]=");
    } else {
      strcat(opName, "[]");
    }
  } else if (match(p, 1, TOKEN_LEFT_PAREN)) {
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after '(' in operator overloading.");
    strcat(opName, "()");
  } else {
    parserError(p, "Invalid operator in operator overloading.");
    if (contextCondition) freeExpr(contextCondition);
    return NULL;
  }

  consume(p, TOKEN_LEFT_PAREN, "Expect '(' after operator symbol.");

  StringList *params = createStringList();
  StringList *paramTypes = createStringList();
  ExprList *paramDefaults = createExprList();
  char *variadicName = NULL;
  if (!check(p, TOKEN_RIGHT_PAREN)) {
    do {
      if (tryParseVariadicParam(p, params, paramTypes, paramDefaults, &variadicName)) break;
      Token param = consume(p, TOKEN_IDENTIFIER, "Expect parameter name.");
      char *paramName = tokenToString(param);
      appendString(params, paramName);
      free(paramName);
      // Record the annotation name in the parallel paramTypes list
      // ("" when unannotated) instead of discarding it, so the type
      // checker builds the real signature (issue #40 follow-up).
      {
        char *ptype = NULL;
        if (match(p, 1, TOKEN_COLON)) {
          if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_VOID) || check(p, TOKEN_FUNC)) {
            ptype = tokenToString(advance(p));
            if (match(p, 1, TOKEN_LESS)) {
              while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
              match(p, 1, TOKEN_GREATER);
            }
          }
        }
        appendString(paramTypes, ptype ? ptype : "");
        free(ptype);
      }
      Expr *defaultExpr = NULL;
      if (match(p, 1, TOKEN_EQUAL)) {
        defaultExpr = expression(p);
      }
      appendExpr(paramDefaults, defaultExpr);
    } while (match(p, 1, TOKEN_COMMA));
  }

  consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after parameters.");
  if (strcmp(opName, "operator-") == 0 && params->count == 0) {
    strcpy(opName, "operator-unary");
  }

  char* opReturnName = NULL;
  if (match(p, 1, TOKEN_COLON) || match(p, 1, TOKEN_ARROW)) {
    if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_VOID) || check(p, TOKEN_FUNC)) {
      opReturnName = tokenToString(advance(p));
      if (match(p, 1, TOKEN_LESS)) {
        while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
        match(p, 1, TOKEN_GREATER);
      }
    }
  }

  StmtList *body = NULL;
  if (isAbstract && match(p, 1, TOKEN_SEMICOLON)) {
    // No body
  } else {
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before body.");
    body = block(p);
  }

  {
    body = applyDefaultParams(p, params, paramDefaults, body, line, variadicName);
    Stmt *stmt = createFuncDeclStmt(opName, params, body, false, access, isStatic, isAbstract, contextCondition, NULL, NULL, line, 0);
    stmt->as.func_decl.variadicName = variadicName;
    stmt->as.func_decl.paramTypes = paramTypes;
    stmt->as.func_decl.paramDefaults = paramDefaults;
    if (opReturnName) {
      stmt->as.func_decl.returnType.name = opReturnName;
      stmt->as.func_decl.returnType.kind = annotationTypeKind(opReturnName);
    }
    return stmt;
  }
}

static Stmt *funcDecl(Parser *p, const char *kind, bool isAsync, AccessLevel access, bool isStatic, bool isAbstract, Expr *contextCondition) {
  Token nameToken;
  if (kind && strcmp(kind, "method") == 0 &&
      (check(p, TOKEN_IDENTIFIER) || isIdentLikeKeyword(peek(p).type) || isUiSoftIdent(p, peek(p).type))) {
    nameToken = advance(p);
  } else {
    nameToken = consume(p, TOKEN_IDENTIFIER, "Expect function name.");
  }
  char *name = tokenToString(nameToken);

  StringList *genericParams = NULL;
  StringList *genericBounds = NULL;
  if (match(p, 1, TOKEN_LESS)) {
      genericParams = createStringList();
      genericBounds = createStringList();
      if (!check(p, TOKEN_GREATER)) {
          do {
              Token typeVar = consume(p, TOKEN_IDENTIFIER, "Expect generic parameter name.");
              char *tvName = tokenToString(typeVar);
              appendString(genericParams, tvName);
              free(tvName);
              if (match(p, 1, TOKEN_COLON)) {
                  Token boundToken = consume(p, TOKEN_IDENTIFIER, "Expect trait bound.");
                  char *bName = tokenToString(boundToken);
                  appendString(genericBounds, bName);
                  free(bName);
              } else {
                  appendString(genericBounds, ""); // Empty string for no bound
              }
          } while (match(p, 1, TOKEN_COMMA));
      }
      consume(p, TOKEN_GREATER, "Expect '>' after generic parameters.");
  }

  consume(p, TOKEN_LEFT_PAREN, "Expect '(' after name.");

  StringList *params = createStringList();
  StringList *paramTypes = createStringList();
  ExprList *paramDefaults = createExprList();
  char *variadicName = NULL;
  if (!check(p, TOKEN_RIGHT_PAREN)) {
    do {
      if (tryParseVariadicParam(p, params, paramTypes, paramDefaults, &variadicName)) break;
      Token param = consume(p, TOKEN_IDENTIFIER, "Expect parameter name.");
      char *paramName = tokenToString(param);
      appendString(params, paramName);
      free(paramName);
      // Record the annotation name in the parallel paramTypes list
      // ("" when unannotated) instead of discarding it, so the type
      // checker builds the real signature (issue #40 follow-up).
      {
        char *ptype = NULL;
        if (match(p, 1, TOKEN_COLON)) {
          if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_VOID) || check(p, TOKEN_FUNC)) {
            ptype = tokenToString(advance(p));
            if (match(p, 1, TOKEN_LESS)) {
              while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
              match(p, 1, TOKEN_GREATER);
            }
          }
        }
        appendString(paramTypes, ptype ? ptype : "");
        free(ptype);
      }
      Expr *defaultExpr = NULL;
      if (match(p, 1, TOKEN_EQUAL)) {
        defaultExpr = expression(p);
      }
      appendExpr(paramDefaults, defaultExpr);
    } while (match(p, 1, TOKEN_COMMA));
  }

  consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after parameters.");

  // Capture the optional return-type annotation instead of discarding
  // it (issue #40): the type checker builds the function's signature
  // from stmt->as.func_decl.returnType for structural checking.
  char* funcReturnName = NULL;
  // Accept both spellings: `func f(): int` and `func f() -> int`.
  // The `receive` syntax already accepts both, and std/lib files
  // (db.prox, encoding.prox) were written with `->`.
  if (match(p, 1, TOKEN_COLON) || match(p, 1, TOKEN_ARROW)) {
    if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_VOID) || check(p, TOKEN_FUNC)) {
      funcReturnName = tokenToString(advance(p));
      if (match(p, 1, TOKEN_LESS)) {
        while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
        match(p, 1, TOKEN_GREATER);
      }
    }
  }

  StmtList *body = NULL;
  // If abstract or interface method, body is optional (expect semicolon)
  if (isAbstract && match(p, 1, TOKEN_SEMICOLON)) {
      // No body
  } else {
      consume(p, TOKEN_LEFT_BRACE, "Expect '{' before body.");
      body = block(p);
  }

  body = applyDefaultParams(p, params, paramDefaults, body, nameToken.line, variadicName);
  Stmt *stmt = createFuncDeclStmt(name, params, body, isAsync, access, isStatic, isAbstract, contextCondition, genericParams, genericBounds, nameToken.line, 0);
  stmt->as.func_decl.variadicName = variadicName;
  stmt->as.func_decl.paramTypes = paramTypes;
  stmt->as.func_decl.paramDefaults = paramDefaults;
  if (funcReturnName) {
      // Ownership transfers to the AST node (freed by freeStmt).
      stmt->as.func_decl.returnType.name = funcReturnName;
      stmt->as.func_decl.returnType.kind = annotationTypeKind(funcReturnName);
  }
  free(name);
  return stmt;
}

static Stmt *classDecl(Parser *p) {
  Token nameToken = isUiSoftIdent(p, peek(p).type)
      ? advance(p)
      : consume(p, TOKEN_IDENTIFIER, "Expect class name.");
  char *name = tokenToString(nameToken);

  StringList *genericParams = NULL;
  StringList *genericBounds = NULL;
  if (match(p, 1, TOKEN_LESS)) {
      genericParams = createStringList();
      genericBounds = createStringList();
      if (!check(p, TOKEN_GREATER)) {
          do {
              Token typeVar = consume(p, TOKEN_IDENTIFIER, "Expect generic parameter name.");
              char *tvName = tokenToString(typeVar);
              appendString(genericParams, tvName);
              free(tvName);
              if (match(p, 1, TOKEN_COLON)) {
                  Token boundToken = consume(p, TOKEN_IDENTIFIER, "Expect trait bound.");
                  char *bName = tokenToString(boundToken);
                  appendString(genericBounds, bName);
                  free(bName);
              } else {
                  appendString(genericBounds, ""); // Empty string for no bound
              }
          } while (match(p, 1, TOKEN_COMMA));
      }
      consume(p, TOKEN_GREATER, "Expect '>' after generic parameters.");
  }

  Expr *superclass = NULL;
  if (match(p, 1, TOKEN_EXTENDS)) {
    Token superToken = consume(p, TOKEN_IDENTIFIER, "Expect superclass name.");
    char *superName = tokenToString(superToken);
    superclass = createVariableExpr(superName, superToken.line, 0);
    free(superName);
  }
  
  StringList *interfaces = NULL;
  if (match(p, 1, TOKEN_IMPLEMENTS)) {
      interfaces = createStringList();
      do {
          Token interfaceName = consume(p, TOKEN_IDENTIFIER, "Expect interface name.");
          char *iName = tokenToString(interfaceName);
          appendString(interfaces, iName);
          free(iName);
      } while (match(p, 1, TOKEN_COMMA));
  }

  consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");

  StmtList *methods = createStmtList();
  while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
    int prevCurrent = p->current;
    // Check for @context decorator
    Expr *contextCondition = NULL;
    if (match(p, 1, TOKEN_AT)) {
         if (match(p, 1, TOKEN_CONTEXT)) {
            consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
            contextCondition = expression(p);
            consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
         } else {
             parserError(p, "Unknown decorator.");
         }
    }

    AccessLevel access = ACCESS_PUBLIC;
    if (match(p, 1, TOKEN_PUBLIC)) access = ACCESS_PUBLIC;
    else if (match(p, 1, TOKEN_PRIVATE)) access = ACCESS_PRIVATE;
    else if (match(p, 1, TOKEN_PROTECTED)) access = ACCESS_PROTECTED;
    
    bool isStatic = false;
    if (match(p, 1, TOKEN_STATIC)) isStatic = true;

    // Check for class fields: let, const, var
    if (match(p, 3, TOKEN_LET, TOKEN_CONST, TOKEN_VAR)) {
      bool isFieldConst = (previous(p).type == TOKEN_CONST);
      Token fieldToken = consume(p, TOKEN_IDENTIFIER, "Expect field name.");
      char *fieldName = tokenToString(fieldToken);
      if (match(p, 1, TOKEN_COLON)) {
        if (check(p, TOKEN_IDENTIFIER)) {
          advance(p);
          if (match(p, 1, TOKEN_LESS)) {
            while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
            match(p, 1, TOKEN_GREATER);
          }
        }
      }
      Expr *initializer = NULL;
      if (match(p, 1, TOKEN_EQUAL)) {
        initializer = expression(p);
      }
      match(p, 1, TOKEN_SEMICOLON);
      Stmt *fieldStmt = createVarDeclStmt(fieldName, initializer, isFieldConst, false, 0, fieldToken.line, 0);
      fieldStmt->as.var_decl.isStatic = isStatic;
      appendStmt(methods, fieldStmt);
      free(fieldName);
      continue;
    }

    bool isAbstract = false;
    if (match(p, 1, TOKEN_ABSTRACT)) isAbstract = true;

    bool isAsync = false; 
    if (match(p, 1, TOKEN_ASYNC)) {
        isAsync = true;
    }

    if (match(p, 1, TOKEN_OPERATOR)) {
        Stmt *opMethod = operatorDecl(p, access, isStatic, isAbstract, contextCondition);
        if (opMethod) appendStmt(methods, opMethod);
        continue;
    }
    
    match(p, 1, TOKEN_FUNC); // optional func keyword
    Stmt *method = funcDecl(p, "method", isAsync, access, isStatic, isAbstract, contextCondition);
    // Append only on success: in panic mode the node is freed
    // below, and appending first would double-free it when the
    // methods list is freed (ownership: appended == owned by list).
    if (method && !p->panicMode) appendStmt(methods, method);
    if (p->panicMode) {
      freeStmt(method);
      p->panicMode = false;
      while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p) &&
             !check(p, TOKEN_FUNC) && !check(p, TOKEN_STATIC) &&
             !check(p, TOKEN_PUBLIC) && !check(p, TOKEN_PRIVATE) &&
             !check(p, TOKEN_PROTECTED) && !check(p, TOKEN_LET) &&
             !check(p, TOKEN_VAR) && !check(p, TOKEN_CONST) &&
             !check(p, TOKEN_OPERATOR)) {
        advance(p);
      }
    }
    if (p->current == prevCurrent && !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
      advance(p);
    }
  }

  consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");

  Stmt *stmt =
      createClassDeclStmt(name, superclass, interfaces, methods, genericParams, genericBounds, nameToken.line, 0);
  free(name);
  return stmt;
}

static Stmt *interfaceDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect interface name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    
    StmtList *methods = createStmtList();
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        int prevCurrent = p->current;
        // Interface methods are public abstract by default
        bool isAsync = false;
        if (match(p, 1, TOKEN_ASYNC)) isAsync = true;
        match(p, 1, TOKEN_FUNC);
        
        // Pass isAbstract = true to allow semicolon body
        Stmt *method = funcDecl(p, "method", isAsync, ACCESS_PUBLIC, false, true, NULL);
        if (method && !p->panicMode) appendStmt(methods, method);
        if (p->panicMode) { freeStmt(method); synchronize(p); }
        if (p->current == prevCurrent && !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) advance(p);
    }
    
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");
    
    Stmt *stmt = createInterfaceDeclStmt(name, methods, nameToken.line, 0);
    free(name);
    return stmt;
}

static Stmt *traitDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect trait name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    
    StmtList *methods = createStmtList();
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        int prevCurrent = p->current;
        bool isAsync = false;
        if (match(p, 1, TOKEN_ASYNC)) isAsync = true;
        match(p, 1, TOKEN_FUNC);
        
        // Traits can have default implementations, so we don't force isAbstract
        // We can look ahead to see if there's a '{' or ';' after parameters
        // For now we'll just parse it as a normal method and if it lacks a body we'll treat it as abstract.
        // `funcDecl` handles missing bodies when `isAbstract` is true, but since we don't know yet,
        // wait, funcDecl requires `isAbstract=true` to allow a missing body. Let's just pass `true` for isAbstract
        // and if a body exists, it'll still parse. Actually `funcDecl` logic:
        // if (isAbstract && match(TOKEN_SEMICOLON)) { ... } else { consume(TOKEN_LEFT_BRACE); body = block(); }
        // So passing `true` for isAbstract perfectly allows BOTH abstract and concrete methods!
        Stmt *method = funcDecl(p, "method", isAsync, ACCESS_PUBLIC, false, true, NULL);
        if (method && !p->panicMode) appendStmt(methods, method);
        if (p->panicMode) { freeStmt(method); synchronize(p); }
        if (p->current == prevCurrent && !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) advance(p);
    }
    
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");
    
    Stmt *stmt = createTraitDeclStmt(name, methods, nameToken.line, 0);
    free(name);
    return stmt;
}

static Stmt *typeAliasDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect type alias name.");
    char *name = tokenToString(nameToken);

    consume(p, TOKEN_EQUAL, "Expect '=' after type alias name.");

    // Simple type parsing for now
    Token targetToken = consume(p, TOKEN_IDENTIFIER, "Expect target type name.");
    TypeInfo targetType = {TYPE_UNKNOWN, tokenToString(targetToken), NULL, NULL, 0, false, NULL};

    consume(p, TOKEN_SEMICOLON, "Expect ';' after type alias declaration.");

    Stmt *stmt = createTypeAliasDeclStmt(name, targetType, nameToken.line, 0);
    free(name);
    return stmt;
}

static Stmt *actorDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect actor name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    
    StmtList *fields = createStmtList();
    StmtList *receives = createStmtList();
    
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        if (match(p, 3, TOKEN_LET, TOKEN_CONST, TOKEN_VAR)) {
            Token fieldToken = consume(p, TOKEN_IDENTIFIER, "Expect field name.");
            char *fieldName = tokenToString(fieldToken);
            if (match(p, 1, TOKEN_COLON)) {
                if (check(p, TOKEN_IDENTIFIER)) {
                    advance(p);
                    if (match(p, 1, TOKEN_LESS)) {
                        while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
                        match(p, 1, TOKEN_GREATER);
                    }
                }
            }
            Expr *initializer = NULL;
            if (match(p, 1, TOKEN_EQUAL)) {
                initializer = expression(p);
            }
            match(p, 1, TOKEN_SEMICOLON);
            Stmt *fieldStmt = createVarDeclStmt(fieldName, initializer, false, false, 0, fieldToken.line, 0);
            appendStmt(fields, fieldStmt);
            free(fieldName);
        } else if (match(p, 1, TOKEN_RECEIVE)) {
            appendStmt(receives, receiveStmt(p));
        } else {
            parserError(p, "Expect field or receive block inside actor.");
            advance(p);
        }
    }
    
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");
    Stmt *stmt = createActorDeclStmt(name, fields, receives, nameToken.line, 0);
    free(name);
    return stmt;
}

// enum Name { A, B = 10, C } desugars to
//   class Name { static const A = 0; static const B = 10; ... }
// so members read as Name.A (statics already work on classes)
// and compare/switch as plain integers. Members without an
// explicit value auto-increment from the last assigned value.
// If `expr` is an integer literal, optionally negated and/or
// parenthesized (e.g. `-5`, `-(5)`, `--5`), store its value
// and return true. Used to resume enum auto-numbering after
// an explicit member value.
static bool enumLiteralInt(Expr *expr, long long *out) {
    if (expr == NULL) return false;
    if (expr->type == EXPR_GROUPING) {
        return enumLiteralInt(expr->as.grouping.expression, out);
    }
    if (expr->type == EXPR_LITERAL && IS_NUMBER(expr->as.literal.value)) {
        *out = (long long)AS_NUMBER(expr->as.literal.value);
        return true;
    }
    if (expr->type == EXPR_UNARY && expr->as.unary.operator != NULL &&
        strcmp(expr->as.unary.operator, "-") == 0) {
        long long inner;
        if (enumLiteralInt(expr->as.unary.right, &inner)) {
            *out = -inner;
            return true;
        }
    }
    return false;
}

static Stmt *enumDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect enum name.");
    char *name = tokenToString(nameToken);
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after enum name.");

    StmtList *fields = createStmtList();
    long long nextValue = 0;
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        if (!check(p, TOKEN_IDENTIFIER)) {
            // consume() cannot make progress on a mismatch, so
            // bail out instead of looping forever (fuzz case).
            parserError(p, "Expect enum member name.");
            break;
        }
        Token memberToken = consume(p, TOKEN_IDENTIFIER, "Expect enum member name.");
        char *memberName = tokenToString(memberToken);
        Expr *value = NULL;
        if (match(p, 1, TOKEN_EQUAL)) {
            value = expression(p);
            long long explicitValue;
            if (enumLiteralInt(value, &explicitValue)) {
                nextValue = explicitValue + 1;
            }
        } else {
            value = createLiteralExpr(NUMBER_VAL((double)nextValue), memberToken.line, 0);
            nextValue++;
        }
        Stmt *field = createVarDeclStmt(memberName, value, true, false, 0, memberToken.line, 0);
        field->as.var_decl.isStatic = true;
        appendStmt(fields, field);
        free(memberName);
        if (check(p, TOKEN_RIGHT_BRACE)) break;
        consume(p, TOKEN_COMMA, "Expect ',' or '}' in enum declaration.");
    }
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}' after enum members.");

    Stmt *stmt = createClassDeclStmt(name, NULL, createStringList(), fields,
                                     createStringList(), createStringList(),
                                     nameToken.line, 0);
    free(name);
    return stmt;
}

// match (subject) { case Pattern => body ... _ => body }
// Statement-position subset of the documented match: patterns
// are equality expressions (compared with ==, like switch), `_`
// is the default branch, and bodies are a block or one
// statement. Desugars to a switch statement (which already
// breaks after each case). Binding/destructuring patterns
// (case Result.Ok(v) => ...) are not supported.
static Stmt *matchStmt(Parser *p) {
    Token keyword = previous(p);
    Expr *subject = NULL;
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
        subject = expression(p);
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after match subject.");
    } else {
        subject = expression(p);
    }
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after match subject.");

    SwitchCaseList *cases = createSwitchCaseList();
    StmtList *defaultCase = NULL;

    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        int armStart = p->current;
        match(p, 1, TOKEN_CASE); // optional, as in the docs example

        bool isWildcard = false;
        Expr *pattern = NULL;
        if (check(p, TOKEN_IDENTIFIER)) {
            Token t = p->tokens[p->current];
            if (t.length == 1 && t.start[0] == '_') {
                advance(p);
                isWildcard = true;
            }
        }
        if (!isWildcard) pattern = ternary(p);

        consume(p, TOKEN_ARROW, "Expect '=>' after match pattern.");

        StmtList *body = NULL;
        if (match(p, 1, TOKEN_LEFT_BRACE)) {
            body = block(p);
        } else {
            body = createStmtList();
            appendStmt(body, statement(p));
        }
        match(p, 1, TOKEN_COMMA); // optional separator

        if (isWildcard) {
            if (defaultCase) {
                parserError(p, "Duplicate '_' branch in match.");
                freeStmtList(defaultCase);
                freeStmtList(body);
            } else {
                defaultCase = body;
            }
        } else {
            appendSwitchCase(cases, pattern, body);
        }
        if (p->current == armStart && !isAtEnd(p)) advance(p); // progress guard
    }
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}' after match arms.");

    return createSwitchStmt(subject, cases, defaultCase, keyword.line, 0);
}

static Stmt *varDecl(Parser *p) {
  bool is_const = (previous(p).type == TOKEN_CONST);
  
  bool isTemporal = false;
  if (match(p, 1, TOKEN_TEMPORAL)) {
      isTemporal = true;
      if (is_const) {
          parserError(p, "CONST variables cannot be temporal (they don't decay).");
      }
  }

  Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect variable name.");
  char *name = tokenToString(nameToken);

  Expr *initializer = NULL;
  if (match(p, 1, TOKEN_EQUAL)) {
    initializer = expression(p);
  }

  int ttl = 0;
  if (isTemporal) {
      // Look for decay clause: decay after 5s
      if (match(p, 1, TOKEN_DECAY)) {
          consume(p, TOKEN_AFTER, "Expect 'after' following 'decay'.");
          Token timeVal = consume(p, TOKEN_NUMBER, "Expect time value (seconds).");
          double val = strtod(timeVal.start, NULL);
          ttl = (int)val;
          // output warning if unit missing?
          if (match(p, 1, TOKEN_IDENTIFIER)) {
             // consume unit (s, ms, etc)
          }
      }
  }

  consume(p, TOKEN_SEMICOLON, "Expect ';' after variable declaration.");
  Stmt *stmt = createVarDeclStmt(name, initializer, is_const, isTemporal, ttl, nameToken.line, 0);
  free(name);
  return stmt;
}

static Stmt *useDecl(Parser *p) {
  StringList *modules = createStringList();

  do {
    // Parse module path like "utils/io"
    if (!check(p, TOKEN_IDENTIFIER) && !check(p, TOKEN_NATIVE)) {
      parserError(p, "Expect module name.");
      break;
    }

    // Build module path safely without fixed-buffer overflow
    Token part = advance(p);
    char *partStr = tokenToString(part);
    size_t pathLen = strlen(partStr);
    size_t pathCap = pathLen + 64;
    char *path = (char *)malloc(pathCap);
    if (!path) {
      free(partStr);
      break;
    }
    memcpy(path, partStr, pathLen + 1);
    free(partStr);

    while (match(p, 1, TOKEN_SLASH) || match(p, 1, TOKEN_DOT)) {
      if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_NATIVE)) {
          part = advance(p);
      } else {
          parserError(p, "Expect module part after separator.");
          break;
      }
      partStr = tokenToString(part);
      size_t partLen = strlen(partStr);
      if (pathLen + 1 + partLen + 1 > pathCap) {
          size_t newCap = pathCap * 2;
          while (newCap < pathLen + 1 + partLen + 1) newCap *= 2;
          char *newPath = (char *)realloc(path, newCap);
          if (!newPath) {
              free(partStr);
              break;
          }
          path = newPath;
          pathCap = newCap;
      }
      path[pathLen++] = '.';
      memcpy(path + pathLen, partStr, partLen + 1);
      pathLen += partLen;
      free(partStr);
    }

    appendString(modules, path);
    if (strcmp(path, "std.ui") == 0) p->uiEnabled = true;
    free(path);
  } while (match(p, 1, TOKEN_COMMA));

  consume(p, TOKEN_SEMICOLON, "Expect ';'.");

  return createUseDeclStmt(modules, previous(p).line, 0);
}

static Stmt *externDecl(Parser *p) {
    Token libToken = consume(p, TOKEN_STRING, "Expect library path string.");
    int libLen = (libToken.type == TOKEN_STRING && libToken.length >= 2) ? libToken.length - 2 : 0;
    char *libPath = (char *)malloc((size_t)libLen + 1);
    if (libPath) {
        if (libLen > 0) memcpy(libPath, libToken.start + 1, (size_t)libLen);
        libPath[libLen] = '\0';
    } else {
        libPath = strdup("");
    }

    Token symToken = consume(p, TOKEN_STRING, "Expect symbol name string.");
    int symLen = (symToken.type == TOKEN_STRING && symToken.length >= 2) ? symToken.length - 2 : 0;
    char *symName = (char *)malloc((size_t)symLen + 1);
    if (symName) {
        if (symLen > 0) memcpy(symName, symToken.start + 1, (size_t)symLen);
        symName[symLen] = '\0';
    } else {
        symName = strdup("");
    }
    
    consume(p, TOKEN_FUNC, "Expect 'func' after extern strings.");
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect function name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_PAREN, "Expect '(' after name.");
    
    StringList *params = createStringList();
    if (!check(p, TOKEN_RIGHT_PAREN)) {
        do {
            Token param = consume(p, TOKEN_IDENTIFIER, "Expect parameter name.");
            char *paramName = tokenToString(param);
            appendString(params, paramName);
            free(paramName);
        } while (match(p, 1, TOKEN_COMMA));
    }
    
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after parameters.");
    consume(p, TOKEN_SEMICOLON, "Expect ';' after extern declaration.");
    
    Stmt *stmt = createExternDeclStmt(libPath, symName, name, params, libToken.line, 0);
    free(libPath);
    free(symName);
    free(name);
    return stmt;
}

static Stmt *intentDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect intent name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
    StringList *params = createStringList();
    StringList *paramTypes = createStringList();
    if (!check(p, TOKEN_RIGHT_PAREN)) {
        do {
            Token param = consume(p, TOKEN_IDENTIFIER, "Expect parameter name.");
            char *paramStr = tokenToString(param);
            appendString(params, paramStr);
            free(paramStr);
            // Record the optional `: type` annotation ("" when
            // unannotated), mirroring funcDecl parameter handling.
            char *ptype = NULL;
            if (match(p, 1, TOKEN_COLON)) {
                if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_VOID) || check(p, TOKEN_FUNC)) {
                    ptype = tokenToString(advance(p));
                    if (match(p, 1, TOKEN_LESS)) {
                        while (!check(p, TOKEN_GREATER) && !isAtEnd(p)) advance(p);
                        match(p, 1, TOKEN_GREATER);
                    }
                }
            }
            appendString(paramTypes, ptype ? ptype : "");
            free(ptype);
        } while (match(p, 1, TOKEN_COMMA));
    }
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");

    TypeInfo returnType = {TYPE_UNKNOWN, NULL, NULL, NULL, 0, false, NULL};
    if (match(p, 1, TOKEN_ARROW)) {
         Token typeTok = consume(p, TOKEN_IDENTIFIER, "Expect return type.");
         returnType.name = tokenToString(typeTok);
         returnType.kind = TYPE_UNKNOWN; 
    }

    consume(p, TOKEN_SEMICOLON, "Expect ';'.");
    Stmt *stmt = createIntentDeclStmt(name, params, returnType, nameToken.line, 0);
    stmt->as.intent_decl.paramTypes = paramTypes;
    free(name);
    return stmt;
}

static Stmt *resolverDecl(Parser *p) {
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect resolver name.");
    char *name = tokenToString(nameToken);

    // Two spellings: legacy `resolver N matches Intent { }` and
    // the parenthesized `resolver N(matches Intent(patterns)) { }`
    // used by the examples.
    bool grouped = match(p, 1, TOKEN_LEFT_PAREN);
    
    // Check "matches"
    Token matchesTok = consume(p, TOKEN_IDENTIFIER, "Expect 'matches' keyword.");
    char *matchesStr = tokenToString(matchesTok);
    if (strcmp(matchesStr, "matches") != 0) {
        parserError(p, "Expect 'matches' after resolver name.");
    }
    free(matchesStr);
    
    Token intentTok = consume(p, TOKEN_IDENTIFIER, "Expect target intent name.");
    char *intentName = tokenToString(intentTok);

    // Optional pattern list: `matches Intent(a, "/users", b) { }`.
    // Identifiers are binders (handler parameters); string/number/
    // bool/null literals match by value at dispatch. No parens is
    // the legacy fallthrough form (patternless resolver).
    ExprList *patterns = NULL;
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
        patterns = createExprList();
        if (!check(p, TOKEN_RIGHT_PAREN)) {
            do {
                if (check(p, TOKEN_IDENTIFIER)) {
                    Token pt = advance(p);
                    char *pname = tokenToString(pt);
                    appendExpr(patterns, createVariableExpr(pname, pt.line, 0));
                    free(pname);
                } else if (check(p, TOKEN_STRING)) {
                    Token pt = advance(p);
                    int slen = pt.length >= 2 ? pt.length - 2 : 0;
                    appendExpr(patterns, createLiteralExpr(
                        OBJ_VAL(copyString(pt.start + 1, slen)), pt.line, 0));
                } else if (check(p, TOKEN_NUMBER)) {
                    Token pt = advance(p);
                    appendExpr(patterns, createLiteralExpr(
                        NUMBER_VAL(strtod(pt.start, NULL)), pt.line, 0));
                } else if (match(p, 1, TOKEN_TRUE)) {
                    appendExpr(patterns, createLiteralExpr(BOOL_VAL(true), previous(p).line, 0));
                } else if (match(p, 1, TOKEN_FALSE)) {
                    appendExpr(patterns, createLiteralExpr(BOOL_VAL(false), previous(p).line, 0));
                } else if (match(p, 1, TOKEN_NULL)) {
                    appendExpr(patterns, createLiteralExpr(NULL_VAL, previous(p).line, 0));
                } else {
                    parserError(p, "Expect resolver pattern (binder or literal).");
                    break;
                }
            } while (match(p, 1, TOKEN_COMMA));
        }
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after resolver patterns.");
    }
    if (grouped) {
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after resolver match.");
    }
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    StmtList *body = block(p); 
    
    Stmt *stmt = createResolverDeclStmt(name, intentName, body, patterns, nameToken.line, 0);
    free(name);
    free(intentName);
    return stmt;
}

// === Statements ===

static Stmt *statement(Parser *p) {
  if (match(p, 1, TOKEN_FOR))
    return forStmt(p);
  if (match(p, 1, TOKEN_IF))
    return ifStmt(p);
  if (match(p, 1, TOKEN_WHILE))
    return whileStmt(p);
  if (match(p, 1, TOKEN_SWITCH))
    return switchStmt(p);
  if (match(p, 1, TOKEN_MATCH))
    return matchStmt(p);
  if (match(p, 1, TOKEN_RESILIENT))
    return resilientStmt(p);
  if (match(p, 1, TOKEN_DEFER))
    return deferStatement(p);
  if (match(p, 1, TOKEN_TRY))
    return tryStmt(p);
  if (match(p, 1, TOKEN_THROW))
    return throwStmt(p);
  if (match(p, 1, TOKEN_RETURN))
    return returnStmt(p);
  if (match(p, 1, TOKEN_BREAK))
    return breakStmt(p);
  if (match(p, 1, TOKEN_CONTINUE))
    return continueStmt(p);
  if (match(p, 1, TOKEN_RECEIVE)) {
    parserError(p, "'receive' blocks are only allowed inside an actor declaration.");
    return receiveStmt(p);
  }
  if (match(p, 1, TOKEN_PRINT))
    return printStmt(p);
  if (match(p, 1, TOKEN_LEFT_BRACE)) {
    StmtList *stmts = block(p);
    return createBlockStmt(stmts, previous(p).line, 0);
  }
    if (match(p, 1, TOKEN_ACTIVATE)) {
        return activateStmt(p);
    }

    // UI Declarations. Tag tokens only begin UI declarations in
    // a file that opted in with `use std.ui;` -- otherwise they
    // are ordinary identifiers (a class named P, a variable
    // named Button, ...), handled by the expression path below.
    if (p->uiEnabled) {
        if (match(p, 1, TOKEN_UI_APP)) return uiAppDecl(p);
        if (match(p, 1, TOKEN_UI_WINDOW)) return uiWindowDecl(p);
        if (match(p, 1, TOKEN_UI_STATE)) return uiStateDecl(p);
        if (match(p, 1, TOKEN_UI_ACTION)) return uiActionDecl(p);

        // Generic UI Component (fallback for other UI tokens)
        if (match(p, 35, TOKEN_UI_CONTAINER, TOKEN_UI_BUTTON, TOKEN_UI_TEXT, TOKEN_UI_INPUT, TOKEN_UI_STYLE,
                  TOKEN_UI_IMAGE, TOKEN_UI_LINK, TOKEN_UI_LIST, TOKEN_UI_ITEM, TOKEN_UI_SECTION,
                  TOKEN_UI_NAV, TOKEN_UI_HEADER, TOKEN_UI_FOOTER, TOKEN_UI_ICON, TOKEN_UI_FORM,
                  TOKEN_UI_LABEL, TOKEN_UI_SELECT, TOKEN_UI_OPTION,
                  TOKEN_UI_TABLE, TOKEN_UI_THEAD, TOKEN_UI_TBODY, TOKEN_UI_TR, TOKEN_UI_TH, TOKEN_UI_TD,
                  TOKEN_UI_VIDEO, TOKEN_UI_AUDIO, TOKEN_UI_CANVAS, TOKEN_UI_PRE, TOKEN_UI_CODE,
                  TOKEN_UI_MAIN, TOKEN_UI_ASIDE,
                  TOKEN_UI_H1, TOKEN_UI_H2, TOKEN_UI_H3, TOKEN_UI_P)) {
            return uiComponentDecl(p);
        }
    } else if (check(p, TOKEN_UI_APP) || check(p, TOKEN_UI_WINDOW)) {
        parserError(p, "UI components require 'use std.ui' to be imported.");
    }

  return exprStmt(p);
}

static Stmt *forStmt(Parser *p) {
  // for-in form: for <ident> in <expr> <statement>, with optional
  // parentheses around "<ident> in <expr>". Desugars to an indexed
  // while loop over $for_items(collection) (list/tensor/string
  // pass through; dictionaries iterate their keys). The index is
  // incremented before the body runs, so `continue` stays correct.
  // The loop variable is scoped to the loop body block.
  bool parenForm = check(p, TOKEN_LEFT_PAREN) &&
                   peekNext(p).type == TOKEN_IDENTIFIER &&
                   p->current + 2 < p->count &&
                   p->tokens[p->current + 2].type == TOKEN_IN;
  if (parenForm) match(p, 1, TOKEN_LEFT_PAREN);
  if (check(p, TOKEN_IDENTIFIER) && (parenForm || peekNext(p).type == TOKEN_IN)) {
    Token varTok = advance(p);
    char *varName = tokenToString(varTok);
    int line = varTok.line;
    consume(p, TOKEN_IN, "Expect 'in' after the loop variable.");
    Expr *collection = expression(p);
    if (parenForm) consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after the collection.");
    Stmt *body = statement(p);

    const char *COLL = "$for_coll";
    const char *IDX = "$for_index";
    StmtList *outer = createStmtList();
    ExprList *itemsArgs = createExprList();
    appendExpr(itemsArgs, collection);
    appendStmt(outer, createVarDeclStmt(COLL,
        createCallExpr(createVariableExpr("$for_items", line, 0), itemsArgs, line, 0),
        false, false, 0, line, 0));
    appendStmt(outer, createVarDeclStmt(IDX, createLiteralExpr(NUMBER_VAL(0), line, 0), false, false, 0, line, 0));

    ExprList *lenArgs = createExprList();
    appendExpr(lenArgs, createVariableExpr(COLL, line, 0));
    Expr *cond = createBinaryExpr(createVariableExpr(IDX, line, 0), "<",
        createCallExpr(createVariableExpr("len", line, 0), lenArgs, line, 0), line, 0);

    StmtList *loopBody = createStmtList();
    appendStmt(loopBody, createVarDeclStmt(varName,
        createIndexExpr(createVariableExpr(COLL, line, 0),
                        createVariableExpr(IDX, line, 0), line, 0),
        false, false, 0, line, 0));
    appendStmt(loopBody, createExpressionStmt(
        createAssignExpr(IDX,
            createBinaryExpr(createVariableExpr(IDX, line, 0), "+",
                             createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0),
            line, 0), line, 0));
    appendStmt(loopBody, body);

    appendStmt(outer, createWhileStmt(cond, createBlockStmt(loopBody, line, 0), line, 0));
    free(varName);
    return createBlockStmt(outer, line, 0);
  }

  consume(p, TOKEN_LEFT_PAREN, "Expect '('.");

  Stmt *initializer = NULL;
  if (match(p, 1, TOKEN_SEMICOLON)) {
    // No initializer
  } else if (match(p, 3, TOKEN_LET, TOKEN_CONST, TOKEN_VAR)) {
    initializer = varDecl(p);
  } else {
    initializer = exprStmt(p);
  }

  Expr *condition = NULL;
  if (!check(p, TOKEN_SEMICOLON)) {
    condition = expression(p);
  }
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");

  Expr *increment = NULL;
  if (!check(p, TOKEN_RIGHT_PAREN)) {
    increment = expression(p);
  }
  consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");

  Stmt *body = statement(p);

  return createForStmt(initializer, condition, increment, body,
                       previous(p).line, 0);
}

static Stmt *ifStmt(Parser *p) {
  consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
  Expr *condition = expression(p);
  consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");

  Stmt *thenBranch = statement(p);
  Stmt *elseBranch = NULL;
  if (match(p, 1, TOKEN_ELSE)) {
    elseBranch = statement(p);
  }

  return createIfStmt(condition, thenBranch, elseBranch, previous(p).line, 0);
}

static Stmt *whileStmt(Parser *p) {
  consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
  Expr *condition = expression(p);
  consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
  Stmt *body = statement(p);

  return createWhileStmt(condition, body, previous(p).line, 0);
}

static Stmt *switchStmt(Parser *p) {
  consume(p, TOKEN_LEFT_PAREN, "Expect '('.");
  Expr *value = expression(p);
  consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
  consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");

  SwitchCaseList *cases = createSwitchCaseList();
  StmtList *defaultCase = NULL;

  while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
    if (match(p, 1, TOKEN_CASE)) {
      Expr *caseValue = expression(p);
      consume(p, TOKEN_COLON, "Expect ':'.");

      StmtList *caseStmts = createStmtList();
      while (!check(p, TOKEN_CASE) && !check(p, TOKEN_DEFAULT) &&
             !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        int prevCurrent = p->current;
        appendStmt(caseStmts, statement(p));
        // Progress guard (canonical block() idiom): a statement
        // that fails to consume any token (e.g. primary() error
        // recovery on `=>`) would otherwise loop forever here.
        if (p->current == prevCurrent && !check(p, TOKEN_CASE) &&
            !check(p, TOKEN_DEFAULT) && !check(p, TOKEN_RIGHT_BRACE) &&
            !isAtEnd(p)) {
          advance(p);
        }
      }

      appendSwitchCase(cases, caseValue, caseStmts);
    } else if (match(p, 1, TOKEN_DEFAULT)) {
      consume(p, TOKEN_COLON, "Expect ':'.");

      if (defaultCase) {
        parserError(p, "Duplicate 'default' branch in switch.");
        freeStmtList(defaultCase);
      }
      defaultCase = createStmtList();
      while (!check(p, TOKEN_CASE) && !check(p, TOKEN_DEFAULT) &&
             !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        int prevCurrent = p->current;
        appendStmt(defaultCase, statement(p));
        if (p->current == prevCurrent && !check(p, TOKEN_CASE) &&
            !check(p, TOKEN_DEFAULT) && !check(p, TOKEN_RIGHT_BRACE) &&
            !isAtEnd(p)) {
          advance(p);
        }
      }
    } else {
      parserError(p, "Expect 'case' or 'default' in switch body.");
      advance(p);
    }
  }

  consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");

  return createSwitchStmt(value, cases, defaultCase, previous(p).line, 0);
}

static Stmt *tryStmt(Parser *p) {
  consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
  StmtList *tryBlock = block(p);

  StmtList *catchBlock = NULL;
  char *catchVar = strdup("err");
  StmtList *finallyBlock = NULL;

  if (match(p, 1, TOKEN_CATCH)) {
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
      Token varToken =
          consume(p, TOKEN_IDENTIFIER, "Expect error variable name.");
      free(catchVar);
      catchVar = tokenToString(varToken);
      consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
    }
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    catchBlock = block(p);
  } else {
    catchBlock = createStmtList();
  }

  if (match(p, 1, TOKEN_FINALLY)) {
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    finallyBlock = block(p);
  }

  Stmt *stmt = createTryCatchStmt(tryBlock, catchVar, catchBlock, finallyBlock,
                                  previous(p).line, 0);
  free(catchVar);
  return stmt;
}

static Stmt *throwStmt(Parser *p) {
  Token keyword = previous(p);
  Expr *value = expression(p);
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");

  return createThrowStmt(value, keyword.line, 0);
}

static Stmt *returnStmt(Parser *p) {
  Token keyword = previous(p);
  Expr *value = NULL;
  if (!check(p, TOKEN_SEMICOLON)) {
    value = expression(p);
  }
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");

  return createReturnStmt(value, keyword.line, 0);
}

static Stmt *breakStmt(Parser *p) {
  Token keyword = previous(p);
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");
  return createBreakStmt(keyword.line, 0);
}

static Stmt *continueStmt(Parser *p) {
  Token keyword = previous(p);
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");
  return createContinueStmt(keyword.line, 0);
}

static Stmt *receiveStmt(Parser *p) {
    Token keyword = previous(p);
    
    char *msgType = NULL;
    char *msgVar = NULL;
    TypeInfo returnType = {TYPE_UNKNOWN, NULL, NULL, NULL, 0, false, NULL};
    
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
        // syntax: receive(msg: any)
        Token varToken = consume(p, TOKEN_IDENTIFIER, "Expect message variable name.");
        msgVar = tokenToString(varToken);
        if (match(p, 1, TOKEN_COLON)) {
            Token typeTok = consume(p, TOKEN_IDENTIFIER, "Expect message type.");
            msgType = tokenToString(typeTok);
        } else {
            msgType = strdup("any");
        }
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after receive arguments.");
        
        if (match(p, 1, TOKEN_ARROW) || match(p, 1, TOKEN_COLON)) {
            Token typeTok = consume(p, TOKEN_IDENTIFIER, "Expect return type.");
            returnType.name = tokenToString(typeTok);
            returnType.kind = TYPE_UNKNOWN; 
        }
    } else {
        // syntax: receive Increment { ... } or receive GetCount: int { ... }
        Token msgTypeToken = consume(p, TOKEN_IDENTIFIER, "Expect message type.");
        msgType = tokenToString(msgTypeToken);
        
        if (match(p, 1, TOKEN_COLON)) {
            Token typeTok = consume(p, TOKEN_IDENTIFIER, "Expect return type.");
            returnType.name = tokenToString(typeTok);
            returnType.kind = TYPE_UNKNOWN; 
        }
    }
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    StmtList *body = block(p);
    
    Stmt *stmt = createReceiveStmt(msgType, msgVar, body, returnType, keyword.line, 0);
    free(msgType);
    if(msgVar) free(msgVar);
    return stmt;
}

static StmtList *block(Parser *p) {
  if (!enterDepth(p)) return createStmtList();
  StmtList *statements = createStmtList();

  while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
    int prevCurrent = p->current;
    Stmt *decl = declaration(p);
    if (p->panicMode) {
      freeStmt(decl);
      synchronize(p);
    } else if (decl) {
      appendStmt(statements, decl);
    }
    if (p->current == prevCurrent && !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
      advance(p);
    }
  }

  consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");
  p->depth--;
  return statements;
}

static Stmt *printStmt(Parser *p) {
  Expr *value = expression(p);
  consume(p, TOKEN_SEMICOLON, "Expect ';' after value.");
  return createPrintStmt(value, previous(p).line, 0);
}

static Stmt *resilientStmt(Parser *p) {
  Token keyword = previous(p);
  
  consume(p, TOKEN_LEFT_BRACE, "Expect '{' after 'resilient'.");
  StmtList *body = block(p);
  
  StmtList *recoveryBody = NULL;
  char *recoveryVar = NULL;
  if (match(p, 1, TOKEN_RECOVERY)) {
      // Optional error variable: recovery (e) { ... } binds the
      // caught exception value, mirroring catch (e) in tryStmt.
      if (match(p, 1, TOKEN_LEFT_PAREN)) {
          Token varToken = consume(p, TOKEN_IDENTIFIER, "Expect recovery variable name.");
          recoveryVar = tokenToString(varToken);
          consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after recovery variable.");
      }
      consume(p, TOKEN_LEFT_BRACE, "Expect '{' after 'recovery'.");
      recoveryBody = block(p);
  }

  Stmt *stmt = createResilientStmt(body, NULL, 0, recoveryBody, recoveryVar, keyword.line, 0);
  free(recoveryVar);
  return stmt;
}


// defer <expr>;  |  defer { <stmts> }
// Desugars to $defer(func() { ... }) - the closure is registered
// on the current frame and run (LIFO) when the frame returns.
// The wrapped code evaluates at exit time, capturing variables
// by reference (unlike Go, arguments are not snapshot).
static Stmt *deferStatement(Parser *p) {
  Token tok = previous(p);
  StmtList *body = createStmtList();
  if (match(p, 1, TOKEN_LEFT_BRACE)) {
    body = block(p);
  } else {
    // A full statement (print(...) is statement-level here, and
    // assignments/calls parse through the expression path).
    appendStmt(body, statement(p));
  }
  Expr *lambda = createLambdaExpr(createStringList(), body, tok.line, 0);
  ExprList *args = createExprList();
  appendExpr(args, lambda);
  Expr *call = createCallExpr(createVariableExpr("$defer", tok.line, 0), args, tok.line, 0);
  return createExpressionStmt(call, tok.line, 0);
}

static Stmt *exprStmt(Parser *p) {
  Expr *expr = expression(p);
  consume(p, TOKEN_SEMICOLON, "Expect ';'.");
  return createExpressionStmt(expr, previous(p).line, 0);
}

// === Expressions ===

static Expr *expression(Parser *p) { return assignment(p); }

static const char *compoundAssignOp(PxTokenType type) {
  switch (type) {
    case TOKEN_PLUS_EQUAL: return "+";
    case TOKEN_MINUS_EQUAL: return "-";
    case TOKEN_STAR_EQUAL: return "*";
    case TOKEN_SLASH_EQUAL: return "/";
    case TOKEN_PERCENT_EQUAL: return "%";
    case TOKEN_AMPERSAND_EQUAL: return "&";
    case TOKEN_PIPE_EQUAL: return "|";
    case TOKEN_CARET_EQUAL: return "^";
    case TOKEN_STAR_STAR_EQUAL: return "**";
    case TOKEN_LESS_LESS_EQUAL: return "<<";
    case TOKEN_GREATER_GREATER_EQUAL: return ">>";
    default: return NULL;
  }
}

static Expr *cloneSimpleExpr(Expr *expr) {
  if (!expr) return NULL;
  switch (expr->type) {
    case EXPR_VARIABLE:
      return createVariableExpr(expr->as.variable.name, expr->line, expr->column);
    case EXPR_THIS:
      return createThisExpr(expr->line, expr->column);
    case EXPR_LITERAL: {
      Expr *lit = createLiteralExpr(expr->as.literal.value, expr->line, expr->column);
      lit->as.literal.isFloatLiteral = expr->as.literal.isFloatLiteral;
      return lit;
    }
    case EXPR_GET: {
      Expr *obj = cloneSimpleExpr(expr->as.get.object);
      if (!obj) return NULL;
      return createGetExpr(obj, expr->as.get.name, expr->line, expr->column);
    }
    case EXPR_INDEX: {
      Expr *tgt = cloneSimpleExpr(expr->as.index.target);
      Expr *idx = cloneSimpleExpr(expr->as.index.index);
      if (!tgt || !idx) {
        freeExpr(tgt);
        freeExpr(idx);
        return NULL;
      }
      return createIndexExpr(tgt, idx, expr->line, expr->column);
    }
    case EXPR_UNARY: {
      Expr *inner = cloneSimpleExpr(expr->as.unary.right);
      if (!inner) return NULL;
      return createUnaryExpr(expr->as.unary.operator, inner, expr->line, expr->column);
    }
    case EXPR_GROUPING: {
      Expr *inner = cloneSimpleExpr(expr->as.grouping.expression);
      if (!inner) return NULL;
      return createGroupingExpr(inner, expr->line, expr->column);
    }
    case EXPR_SAFE_GET: {
      Expr *obj = cloneSimpleExpr(expr->as.safe_get.object);
      if (!obj) return NULL;
      return createSafeGetExpr(obj, expr->as.safe_get.name, expr->line, expr->column);
    }
    case EXPR_SAFE_INDEX: {
      Expr *tgt = cloneSimpleExpr(expr->as.safe_index.target);
      Expr *idx = cloneSimpleExpr(expr->as.safe_index.index);
      if (!tgt || !idx) {
        freeExpr(tgt);
        freeExpr(idx);
        return NULL;
      }
      return createSafeIndexExpr(tgt, idx, expr->line, expr->column);
    }
    default:
      return NULL;
  }
}


// Build prefix/postfix ++/-- by desugaring onto existing nodes:
//   ++t  ->  t = $incdec(t, 1)          (assignment yields new value)
//   t++  ->  (t = $incdec(t, 1)) - 1    (yields the old value)
// $incdec validates both operands are numbers before any store, so
// a non-numeric target errors without mutating. Takes ownership of
// target on every path (returns NULL after a parse error).
static Expr *buildIncDecExpr(Parser *p, Expr *target, bool increment,
                             bool prefix, int line) {
  if (!target) return NULL;
  const char *deltaOp = increment ? "+" : "-";
  (void)deltaOp;
  Expr *delta = createLiteralExpr(NUMBER_VAL(increment ? 1 : -1), line, 0);

  if (target->type == EXPR_VARIABLE) {
    Expr *read = createVariableExpr(target->as.variable.name, line, 0);
    ExprList *callArgs = createExprList();
    appendExpr(callArgs, read);
    appendExpr(callArgs, delta);
    Expr *rhs = createCallExpr(createVariableExpr("$incdec", line, 0), callArgs, line, 0);
    Expr *assign = createAssignExpr(target->as.variable.name, rhs, line, 0);
    freeExpr(target);
    if (prefix) return assign;
    return createBinaryExpr(assign, increment ? "-" : "+",
                            createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0);
  }

  if (target->type == EXPR_GET) {
    Expr *lhsRead = cloneSimpleExpr(target);
    if (!lhsRead) {
      parserError(p, "Increment/decrement target object must not contain complex expressions.");
      freeExpr(target);
      freeExpr(delta);
      return NULL;
    }
    ExprList *callArgs = createExprList();
    appendExpr(callArgs, lhsRead);
    appendExpr(callArgs, delta);
    Expr *rhs = createCallExpr(createVariableExpr("$incdec", line, 0), callArgs, line, 0);
    Expr *setExpr = createSetExpr(target->as.get.object, target->as.get.name, rhs, line, 0);
    target->as.get.object = NULL;
    freeExpr(target);
    if (prefix) return setExpr;
    return createBinaryExpr(setExpr, increment ? "-" : "+",
                            createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0);
  }

  if (target->type == EXPR_INDEX) {
    Expr *lhsRead = cloneSimpleExpr(target);
    if (!lhsRead) {
      parserError(p, "Increment/decrement target must not contain complex expressions.");
      freeExpr(target);
      freeExpr(delta);
      return NULL;
    }
    ExprList *callArgs = createExprList();
    appendExpr(callArgs, lhsRead);
    appendExpr(callArgs, delta);
    Expr *rhs = createCallExpr(createVariableExpr("$incdec", line, 0), callArgs, line, 0);
    Expr *setIdx = createSetIndexExpr(target->as.index.target, target->as.index.index, rhs, line, 0);
    target->as.index.target = NULL;
    target->as.index.index = NULL;
    freeExpr(target);
    if (prefix) return setIdx;
    return createBinaryExpr(setIdx, increment ? "-" : "+",
                            createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0);
  }

  parserError(p, "Increment/decrement target must be a variable, property, or index.");
  freeExpr(target);
  freeExpr(delta);
  return NULL;
}

// Slice assignment support: xs[a:b:c] parses (in call()) as a
// $seq_slice(xs, a, b, c) call; assignment() recognizes that shape
// and rewrites `xs[a:b:c] = v` to $seq_slice_assign(xs, a, b, c, v).
static bool isSeqSliceCall(Expr *e) {
  return e && e->type == EXPR_CALL && e->as.call.callee &&
         e->as.call.callee->type == EXPR_VARIABLE &&
         strcmp(e->as.call.callee->as.variable.name, "$seq_slice") == 0 &&
         e->as.call.arguments && e->as.call.arguments->count == 4;
}

static Expr *assignment(Parser *p) {
  Expr *expr = actorMessaging(p);
  if (!expr) return NULL;

  if (match(p, 12, TOKEN_EQUAL, TOKEN_PLUS_EQUAL, TOKEN_MINUS_EQUAL,
            TOKEN_STAR_EQUAL, TOKEN_SLASH_EQUAL, TOKEN_PERCENT_EQUAL,
            TOKEN_AMPERSAND_EQUAL, TOKEN_PIPE_EQUAL, TOKEN_CARET_EQUAL,
            TOKEN_STAR_STAR_EQUAL, TOKEN_LESS_LESS_EQUAL, TOKEN_GREATER_GREATER_EQUAL)) {
    Token equals = previous(p);
    Expr *value = assignment(p);
    const char *op = compoundAssignOp(equals.type);

    if (expr->type == EXPR_VARIABLE) {
      if (op) {
        Expr *rhs = createBinaryExpr(expr, op, value, equals.line, 0);
        return createAssignExpr(expr->as.variable.name, rhs, equals.line, 0);
      }
      Expr *assignExpr = createAssignExpr(expr->as.variable.name, value, equals.line, 0);
      freeExpr(expr);
      return assignExpr;
    } else if (expr->type == EXPR_GET) {
      if (op) {
        Expr *lhsRead = cloneSimpleExpr(expr);
        if (!lhsRead) {
          parserError(p, "Compound assignment target object must not contain complex expressions.");
          freeExpr(expr);
          freeExpr(value);
          return NULL;
        }
        Expr *rhs = createBinaryExpr(lhsRead, op, value, equals.line, 0);
        Expr *setExpr = createSetExpr(expr->as.get.object, expr->as.get.name, rhs, equals.line, 0);
        expr->as.get.object = NULL;
        freeExpr(expr);
        return setExpr;
      }
      Expr *setExpr = createSetExpr(expr->as.get.object, expr->as.get.name, value, equals.line, 0);
      expr->as.get.object = NULL;
      freeExpr(expr);
      return setExpr;
    } else if (expr->type == EXPR_INDEX) {
      if (op) {
        Expr *lhsRead = cloneSimpleExpr(expr);
        if (!lhsRead) {
          parserError(p, "Compound index assignment target must not contain complex expressions.");
          freeExpr(expr);
          freeExpr(value);
          return NULL;
        }
        Expr *rhs = createBinaryExpr(lhsRead, op, value, equals.line, 0);
        Expr *setIdxExpr = createSetIndexExpr(expr->as.index.target, expr->as.index.index, rhs, equals.line, 0);
        expr->as.index.target = NULL;
        expr->as.index.index = NULL;
        freeExpr(expr);
        return setIdxExpr;
      }
      Expr *setIdxExpr = createSetIndexExpr(expr->as.index.target, expr->as.index.index, value, equals.line, 0);
      expr->as.index.target = NULL;
      expr->as.index.index = NULL;
      freeExpr(expr);
      return setIdxExpr;
    } else if (isSeqSliceCall(expr)) {
      // Slice assignment xs[a:b:c] = v (plain '=' only; compound
      // operators would evaluate the slice parts twice).
      if (op) {
        parserError(p, "Compound slice assignment is not supported; use plain '='.");
        freeExpr(expr);
        freeExpr(value);
        return NULL;
      }
      ExprList *sliceParts = expr->as.call.arguments;
      ExprList *assignArgs = createExprList();
      for (int i = 0; i < 4; i++) appendExpr(assignArgs, sliceParts->items[i]);
      appendExpr(assignArgs, value);
      Expr *assignCall = createCallExpr(createVariableExpr("$seq_slice_assign", equals.line, 0), assignArgs, equals.line, 0);
      // Free the $seq_slice call shell without its moved parts.
      sliceParts->count = 0;
      freeExpr(expr->as.call.callee);
      freeExprList(sliceParts);
      FREE(&vm, Expr, expr);
      return assignCall;
    }

    parserError(p, "Invalid assignment target.");
    freeExpr(value);
  }

  return expr;
}

static Expr *actorMessaging(Parser *p) {
  Expr *expr = ternary(p);
  if (match(p, 1, TOKEN_BANG)) {
    Token op = previous(p);
    Expr *message = ternary(p);
    expr = createActorSendExpr(expr, message, op.line, 0);
  }
  return expr;
}

static Expr *ternary(Parser *p) {
  Expr *expr = coalesce(p);

  if (match(p, 1, TOKEN_QUESTION)) {
    Expr *thenBranch = expression(p);
    if (!match(p, 1, TOKEN_COLON)) {
        return createActorRequestExpr(expr, thenBranch, expr->line, expr->column);
    }
    Expr *elseBranch = ternary(p);
    return createTernaryExpr(expr, thenBranch, elseBranch, expr->line, expr->column);
  }

  return expr;
}

static Expr *coalesce(Parser *p) {
  Expr *expr = orExpr(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 1, TOKEN_QUESTION_QUESTION)) {
    Token op = previous(p);
    Expr *right = orExpr(p);
    expr = createCoalesceExpr(expr, right, op.line, 0);
  }

  return expr;
}

static Expr *orExpr(Parser *p) {
  Expr *expr = andExpr(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 2, TOKEN_PIPE_PIPE, TOKEN_OR)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = andExpr(p);
    expr = createLogicalExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }

  return expr;
}

static Expr *andExpr(Parser *p) {
  Expr *expr = bitwiseOr(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 2, TOKEN_AMPERSAND_AMPERSAND, TOKEN_AND)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = bitwiseOr(p);
    expr = createLogicalExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }

  return expr;
}

static Expr *bitwiseOr(Parser *p) {
  Expr *expr = bitwiseXor(p);
  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 1, TOKEN_PIPE)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = bitwiseXor(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }
  return expr;
}

static Expr *bitwiseXor(Parser *p) {
  Expr *expr = bitwiseAnd(p);
  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 1, TOKEN_CARET)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = bitwiseAnd(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }
  return expr;
}

static Expr *bitwiseAnd(Parser *p) {
  Expr *expr = equality(p);
  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 1, TOKEN_AMPERSAND)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = equality(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }
  return expr;
}

static Expr *equality(Parser *p) {
  Expr *expr = comparison(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 3, TOKEN_EQUAL_EQUAL, TOKEN_BANG_EQUAL, TOKEN_IN)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = comparison(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }

  return expr;
}

static Expr *comparison(Parser *p) {
  Expr *expr = bitwiseShift(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH) {
    if (match(p, 4, TOKEN_GREATER, TOKEN_GREATER_EQUAL, TOKEN_LESS,
              TOKEN_LESS_EQUAL)) {
      Token op = previous(p);
      char *opStr = tokenToString(op);
      Expr *right = bitwiseShift(p);
      expr = createBinaryExpr(expr, opStr, right, op.line, 0);
      free(opStr);
    } else if (match(p, 1, TOKEN_IS)) {
      // Type test: lhs is Type / lhs is not Type, desugared to the
      // $type_is native (primitive checks + class-hierarchy walk).
      Token op = previous(p);
      bool negate = false;
      if (check(p, TOKEN_IDENTIFIER)) {
        char *peekStr = tokenToString(peek(p));
        if (peekStr && strcmp(peekStr, "not") == 0) {
          advance(p);
          negate = true;
        }
        free(peekStr);
      }
      if (check(p, TOKEN_IDENTIFIER) || check(p, TOKEN_NULL) ||
          check(p, TOKEN_TENSOR) || check(p, TOKEN_CLASS)) {
        Token typeTok = advance(p);
        char *typeName = tokenToString(typeTok);
        ExprList *testArgs = createExprList();
        appendExpr(testArgs, expr);
        appendExpr(testArgs, createLiteralExpr(
            OBJ_VAL(copyString(typeName, (int)strlen(typeName))), op.line, 0));
        free(typeName);
        Expr *test = createCallExpr(createVariableExpr("$type_is", op.line, 0), testArgs, op.line, 0);
        expr = negate ? createUnaryExpr("!", test, op.line, 0) : test;
      } else {
        parserError(p, "Expect type name after 'is'.");
        expr = createLiteralExpr(NULL_VAL, op.line, 0);
      }
    } else {
      break;
    }
  }

  return expr;
}

static Expr *bitwiseShift(Parser *p) {
  Expr *expr = term(p);
  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 2, TOKEN_LESS_LESS, TOKEN_GREATER_GREATER)) {
     Token op = previous(p);
     char *opStr = tokenToString(op);
     Expr *right = term(p);
     expr = createBinaryExpr(expr, opStr, right, op.line, 0);
     free(opStr);
  }
  return expr;
}

static Expr *term(Parser *p) {
  Expr *expr = factor(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 2, TOKEN_PLUS, TOKEN_MINUS)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = factor(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }

  return expr;
}

// Power binds tighter than the other factor operators and is
// right-associative: 2**3**2 == 2**(3**2) == 512, while
// 2*3**2 == 2*(3**2) == 18. (It previously shared factor's
// left-associative loop — and emitted no opcode at all.)
static Expr *power(Parser *p) {
  Expr *expr = unary(p);

  if (match(p, 1, TOKEN_STAR_STAR)) {
    if (!enterDepth(p)) return expr;
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = power(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
    p->depth--;
  }

  return expr;
}

static Expr *factor(Parser *p) {
  Expr *expr = power(p);

  int opIter = 0;
  while (opIter++ < MAX_PARSE_DEPTH && match(p, 4, TOKEN_SLASH, TOKEN_STAR, TOKEN_PERCENT, TOKEN_AT)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = power(p);
    expr = createBinaryExpr(expr, opStr, right, op.line, 0);
    free(opStr);
  }

  return expr;
}


// --- Spread (`...`) desugaring -----------------------------------
// `[...a, x, ...b]` compiles to nested internal calls:
//   $list_extend($list_push($list_extend($list_new(), a), x), b)
// `{...d, "k": v}` likewise with $dict_new/$dict_merge/$dict_set1,
// and `f(...xs, y)` becomes `$call_spread(f, <list form>)`.
// Evaluation stays left-to-right; each operand evaluates once.

typedef struct {
  Expr **items;
  bool *spreads;
  int count;
  int capacity;
} SpreadList;

static void spreadListInit(SpreadList *l) {
  l->items = NULL; l->spreads = NULL; l->count = 0; l->capacity = 0;
}

static void spreadListPush(SpreadList *l, Expr *e, bool spread) {
  if (l->count == l->capacity) {
    int nc = l->capacity > 0 ? l->capacity * 2 : 8;
    l->items = (Expr **)realloc(l->items, sizeof(Expr *) * (size_t)nc);
    l->spreads = (bool *)realloc(l->spreads, sizeof(bool) * (size_t)nc);
    l->capacity = nc;
  }
  l->items[l->count] = e;
  l->spreads[l->count] = spread;
  l->count++;
}

static void spreadListFree(SpreadList *l) {
  free(l->items); free(l->spreads);
  l->items = NULL; l->spreads = NULL; l->count = 0; l->capacity = 0;
}

static bool spreadListAnySpread(const SpreadList *l) {
  for (int i = 0; i < l->count; i++) if (l->spreads[i]) return true;
  return false;
}

static Expr *buildInternalCall0(const char *name, int line) {
  return createCallExpr(createVariableExpr(name, line, 0), createExprList(), line, 0);
}

static Expr *buildInternalCall2(const char *name, int line, Expr *a, Expr *b) {
  ExprList *args = createExprList();
  appendExpr(args, a);
  appendExpr(args, b);
  return createCallExpr(createVariableExpr(name, line, 0), args, line, 0);
}

static Expr *buildInternalCall3(const char *name, int line, Expr *a, Expr *b, Expr *c) {
  ExprList *args = createExprList();
  appendExpr(args, a);
  appendExpr(args, b);
  appendExpr(args, c);
  return createCallExpr(createVariableExpr(name, line, 0), args, line, 0);
}

static Expr *buildSpreadListExpr(SpreadList *l, int line) {
  Expr *acc = buildInternalCall0("$list_new", line);
  for (int i = 0; i < l->count; i++) {
    acc = buildInternalCall2(l->spreads[i] ? "$list_extend" : "$list_push",
                             line, acc, l->items[i]);
  }
  return acc;
}

typedef struct {
  Expr **keys;    // NULL when spread is true
  Expr **values;  // pair value, or the spread operand
  bool *spreads;
  int count;
  int capacity;
} SpreadDict;

static void spreadDictInit(SpreadDict *d) {
  d->keys = NULL; d->values = NULL; d->spreads = NULL; d->count = 0; d->capacity = 0;
}

static void spreadDictPush(SpreadDict *d, Expr *key, Expr *value, bool spread) {
  if (d->count == d->capacity) {
    int nc = d->capacity > 0 ? d->capacity * 2 : 8;
    d->keys = (Expr **)realloc(d->keys, sizeof(Expr *) * (size_t)nc);
    d->values = (Expr **)realloc(d->values, sizeof(Expr *) * (size_t)nc);
    d->spreads = (bool *)realloc(d->spreads, sizeof(bool) * (size_t)nc);
    d->capacity = nc;
  }
  d->keys[d->count] = key;
  d->values[d->count] = value;
  d->spreads[d->count] = spread;
  d->count++;
}

static void spreadDictFree(SpreadDict *d) {
  free(d->keys); free(d->values); free(d->spreads);
  d->keys = NULL; d->values = NULL; d->spreads = NULL; d->count = 0; d->capacity = 0;
}

static bool spreadDictAnySpread(const SpreadDict *d) {
  for (int i = 0; i < d->count; i++) if (d->spreads[i]) return true;
  return false;
}

static Expr *buildSpreadDictExpr(SpreadDict *d, int line) {
  Expr *acc = buildInternalCall0("$dict_new", line);
  for (int i = 0; i < d->count; i++) {
    if (d->spreads[i]) {
      acc = buildInternalCall2("$dict_merge", line, acc, d->values[i]);
    } else {
      acc = buildInternalCall3("$dict_set1", line, acc, d->keys[i], d->values[i]);
    }
  }
  return acc;
}

static void parseSpreadDictEntry(Parser *p, SpreadDict *d) {
  if (match(p, 1, TOKEN_DOT_DOT_DOT)) {
    spreadDictPush(d, NULL, expression(p), true);
  } else {
    Expr *key = expression(p);
    consume(p, TOKEN_COLON, "Expect ':'.");
    Expr *value = expression(p);
    spreadDictPush(d, key, value, false);
  }
}

static Expr *unaryImpl(Parser *p, bool allowRange) {
  if (!enterDepth(p)) return createLiteralExpr(NULL_VAL, previous(p).line, 0);
  Expr *expr;
  if (match(p, 1, TOKEN_TYPEOF)) {
    Token op = previous(p);
    Expr *operand = unaryImpl(p, false);
    ExprList *typeArgs = createExprList();
    appendExpr(typeArgs, operand);
    expr = createCallExpr(createVariableExpr("type_of", op.line, 0), typeArgs, op.line, 0);
  } else if (match(p, 1, TOKEN_AWAIT)) {
      Token op = previous(p);
      Expr *right = unaryImpl(p, false);
      expr = createAwaitExpr(right, op.line, 0);
  } else if (match(p, 1, TOKEN_PLUS)) {
    // Unary plus: numeric identity with type validation, desugared
    // to $incdec(x, 0) (the ++/-- native).
    Token op = previous(p);
    Expr *operand = unaryImpl(p, false);
    ExprList *plusArgs = createExprList();
    appendExpr(plusArgs, operand);
    appendExpr(plusArgs, createLiteralExpr(NUMBER_VAL(0), op.line, 0));
    expr = createCallExpr(createVariableExpr("$incdec", op.line, 0), plusArgs, op.line, 0);
  } else if (match(p, 2, TOKEN_PLUS_PLUS, TOKEN_MINUS_MINUS)) {
    Token op = previous(p);
    Expr *operand = call(p);
    expr = buildIncDecExpr(p, operand, op.type == TOKEN_PLUS_PLUS, true, op.line);
    if (!expr) expr = createLiteralExpr(NULL_VAL, op.line, 0);
  } else if (match(p, 3, TOKEN_BANG, TOKEN_MINUS, TOKEN_TILDE)) {
    Token op = previous(p);
    char *opStr = tokenToString(op);
    Expr *right = unaryImpl(p, false);
    Expr *wrapped = createUnaryExpr(opStr, right, op.line, 0);
    free(opStr);
    expr = wrapped;
  } else {
    expr = call(p);
  }

  // Range literals bind at unary level (tighter than + and -):
  // a..b is [a, a+1, ..., b); a..=b includes b. The high bound
  // is a unary expression, so 5..-1 is a valid empty range and
  // -5..5 ranges from -5 (the minus applies to the low bound,
  // which is why prefix operands parse with allowRange=false:
  // the range check runs only at the outermost unary level).
  while (allowRange && match(p, 1, TOKEN_DOT_DOT)) {
    Token op = previous(p);
    bool inclusive = match(p, 1, TOKEN_EQUAL);
    Expr *hi = unary(p);
    expr = buildRangeExpr(expr, hi, inclusive, op.line);
  }

  p->depth--;
  return expr;
}

static Expr *unary(Parser *p) {
  return unaryImpl(p, true);
}

static Expr *call(Parser *p) {
  Expr *expr = primary(p);

  while (true) {
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
      int callLine = previous(p).line;
      SpreadList arguments;
      spreadListInit(&arguments);
      if (!check(p, TOKEN_RIGHT_PAREN)) {
        do {
          bool argSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
          spreadListPush(&arguments, expression(p), argSpread);
        } while (match(p, 1, TOKEN_COMMA));
      }
      consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
      if (spreadListAnySpread(&arguments)) {
        Expr *argList = buildSpreadListExpr(&arguments, callLine);
        expr = buildInternalCall2("$call_spread", callLine, expr, argList);
      } else {
        ExprList *plainArgs = createExprList();
        for (int i = 0; i < arguments.count; i++) appendExpr(plainArgs, arguments.items[i]);
        expr = createCallExpr(expr, plainArgs, previous(p).line, 0);
      }
      spreadListFree(&arguments);
    } else if (match(p, 1, TOKEN_DOT)) {
      // Allow keywords as property names (e.g. std.io.print)
      Token name;
      if (check(p, TOKEN_IDENTIFIER) || isIdentLikeKeyword(peek(p).type) || isUiSoftIdent(p, peek(p).type)) {
          // It's an identifier or soft keyword usable as a member/property name.
          name = advance(p);
      } else {
          parserError(p, "Expect property name.");
          name = peek(p); // Recover
      }
      
      char *nameStr = tokenToString(name);
      if (check(p, TOKEN_LEFT_PAREN) && expr->type != EXPR_SUPER) {
        // Method call: OP_INVOKE dispatches without allocating a
        // bound method (instances, classes, modules, builtins).
        // Spread arguments lower to OP_INVOKE_SPREAD with a built
        // argument list (arguments[0]), keeping builtin-receiver
        // dispatch intact.
        advance(p);
        SpreadList arguments;
        spreadListInit(&arguments);
        if (!check(p, TOKEN_RIGHT_PAREN)) {
          do {
            bool argSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
            spreadListPush(&arguments, expression(p), argSpread);
          } while (match(p, 1, TOKEN_COMMA));
        }
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
        if (spreadListAnySpread(&arguments)) {
          ExprList *argListHolder = createExprList();
          appendExpr(argListHolder, buildSpreadListExpr(&arguments, name.line));
          expr = createInvokeExpr(expr, nameStr, argListHolder, name.line, 0);
          expr->as.invoke.spread = true;
        } else {
          ExprList *plainArgs = createExprList();
          for (int i = 0; i < arguments.count; i++) appendExpr(plainArgs, arguments.items[i]);
          expr = createInvokeExpr(expr, nameStr, plainArgs, name.line, 0);
        }
        spreadListFree(&arguments);
      } else {
        expr = createGetExpr(expr, nameStr, name.line, 0);
      }
      free(nameStr);
    } else if (match(p, 1, TOKEN_LEFT_BRACKET)) {
      int bracketLine = previous(p).line;
      Expr *sliceStart = NULL;
      if (!check(p, TOKEN_COLON)) sliceStart = expression(p);
      if (match(p, 1, TOKEN_COLON)) {
        // Slice form: target[start:end:step] with any part omissible.
        // Desugars to the $seq_slice native; nil marks omitted parts
        // (the native applies Python-style defaults/clamping).
        Expr *sliceEnd = NULL;
        Expr *sliceStep = NULL;
        if (!check(p, TOKEN_RIGHT_BRACKET) && !check(p, TOKEN_COLON)) {
          sliceEnd = expression(p);
        }
        if (match(p, 1, TOKEN_COLON) && !check(p, TOKEN_RIGHT_BRACKET)) {
          sliceStep = expression(p);
        }
        consume(p, TOKEN_RIGHT_BRACKET, "Expect ']' after slice.");
        ExprList *sliceArgs = createExprList();
        appendExpr(sliceArgs, expr);
        appendExpr(sliceArgs, sliceStart ? sliceStart : createLiteralExpr(NIL_VAL, bracketLine, 0));
        appendExpr(sliceArgs, sliceEnd ? sliceEnd : createLiteralExpr(NIL_VAL, bracketLine, 0));
        appendExpr(sliceArgs, sliceStep ? sliceStep : createLiteralExpr(NIL_VAL, bracketLine, 0));
        expr = createCallExpr(createVariableExpr("$seq_slice", bracketLine, 0), sliceArgs, bracketLine, 0);
      } else {
        consume(p, TOKEN_RIGHT_BRACKET, "Expect ']'.");
        expr = createIndexExpr(expr, sliceStart, bracketLine, 0);
      }
    } else if (match(p, 2, TOKEN_PLUS_PLUS, TOKEN_MINUS_MINUS)) {
      Token op = previous(p);
      Expr *built = buildIncDecExpr(p, expr, op.type == TOKEN_PLUS_PLUS, false, op.line);
      expr = built ? built : createLiteralExpr(NULL_VAL, op.line, 0);
    } else if (match(p, 1, TOKEN_QUESTION_DOT)) {
      int line = previous(p).line;
      if (match(p, 1, TOKEN_LEFT_BRACKET)) {
        Expr *sliceStart = NULL;
        if (!check(p, TOKEN_COLON)) sliceStart = expression(p);
        if (match(p, 1, TOKEN_COLON)) {
          // Safe slice recv?.[a:b:c] desugars to
          // recv == null ? null : $seq_slice(recv, a, b, c).
          // The receiver is needed twice, so only simple receivers
          // (variable/property/index/safe-navigation chains) clone.
          Expr *recvClone = cloneSimpleExpr(expr);
          Expr *sliceEnd = NULL;
          Expr *sliceStep = NULL;
          if (!check(p, TOKEN_RIGHT_BRACKET) && !check(p, TOKEN_COLON)) {
            sliceEnd = expression(p);
          }
          if (match(p, 1, TOKEN_COLON) && !check(p, TOKEN_RIGHT_BRACKET)) {
            sliceStep = expression(p);
          }
          consume(p, TOKEN_RIGHT_BRACKET, "Expect ']' after slice.");
          if (recvClone) {
            ExprList *sliceArgs = createExprList();
            appendExpr(sliceArgs, recvClone);
            appendExpr(sliceArgs, sliceStart ? sliceStart : createLiteralExpr(NIL_VAL, line, 0));
            appendExpr(sliceArgs, sliceEnd ? sliceEnd : createLiteralExpr(NIL_VAL, line, 0));
            appendExpr(sliceArgs, sliceStep ? sliceStep : createLiteralExpr(NIL_VAL, line, 0));
            Expr *sliceCall = createCallExpr(createVariableExpr("$seq_slice", line, 0), sliceArgs, line, 0);
            Expr *nullCheck = createBinaryExpr(expr, "==", createLiteralExpr(NULL_VAL, line, 0), line, 0);
            expr = createTernaryExpr(nullCheck, createLiteralExpr(NULL_VAL, line, 0), sliceCall, line, 0);
          } else {
            parserError(p, "Safe slice requires a simple receiver expression.");
            freeExpr(expr);
            freeExpr(sliceStart);
            freeExpr(sliceEnd);
            freeExpr(sliceStep);
            expr = createLiteralExpr(NULL_VAL, line, 0);
          }
        } else {
          consume(p, TOKEN_RIGHT_BRACKET, "Expect ']' after ?. index.");
          expr = createSafeIndexExpr(expr, sliceStart, line, 0);
        }
      } else if (check(p, TOKEN_IDENTIFIER) || isIdentLikeKeyword(peek(p).type) || isUiSoftIdent(p, peek(p).type)) {
        Token name = advance(p);
        char *nameStr = tokenToString(name);
        if (match(p, 1, TOKEN_LEFT_PAREN)) {
          SpreadList arguments;
          spreadListInit(&arguments);
          if (!check(p, TOKEN_RIGHT_PAREN)) {
            do {
              bool argSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
              spreadListPush(&arguments, expression(p), argSpread);
            } while (match(p, 1, TOKEN_COMMA));
          }
          consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after ?. arguments.");
          if (spreadListAnySpread(&arguments)) {
            ExprList *argListHolder = createExprList();
            appendExpr(argListHolder, buildSpreadListExpr(&arguments, line));
            expr = createSafeInvokeExpr(expr, nameStr, argListHolder, line, 0);
            expr->as.safe_invoke.spread = true;
          } else {
            ExprList *plainArgs = createExprList();
            for (int i = 0; i < arguments.count; i++) appendExpr(plainArgs, arguments.items[i]);
            expr = createSafeInvokeExpr(expr, nameStr, plainArgs, line, 0);
          }
          spreadListFree(&arguments);
        } else {
          expr = createSafeGetExpr(expr, nameStr, line, 0);
        }
        free(nameStr);
      } else {
        parserError(p, "Expect property name, '[', or method call after '?.'.");
      }
    } else if (check(p, TOKEN_QUESTION)) {
      Token next = peekNext(p);
      bool isUnwrap = false;
      switch (next.type) {
          case TOKEN_SEMICOLON:
          case TOKEN_RIGHT_PAREN:
          case TOKEN_RIGHT_BRACE:
          case TOKEN_RIGHT_BRACKET:
          case TOKEN_COMMA:
          case TOKEN_DOT:
          case TOKEN_PLUS:
          case TOKEN_MINUS:
          case TOKEN_STAR:
          case TOKEN_SLASH:
          case TOKEN_PERCENT:
          case TOKEN_EQUAL_EQUAL:
          case TOKEN_BANG_EQUAL:
          case TOKEN_GREATER:
          case TOKEN_GREATER_EQUAL:
          case TOKEN_LESS:
          case TOKEN_LESS_EQUAL:
          case TOKEN_PIPE:
          case TOKEN_PIPE_PIPE:
          case TOKEN_AMPERSAND:
          case TOKEN_AMPERSAND_AMPERSAND:
          case TOKEN_CARET:
          case TOKEN_QUESTION_DOT:
          case TOKEN_QUESTION_QUESTION:
          case TOKEN_EOF:
              isUnwrap = true;
              break;
          default:
              isUnwrap = false;
      }

      if (isUnwrap && (next.type == TOKEN_PLUS || next.type == TOKEN_MINUS)) {
          // Disambiguate ternary `cond ? -1 : 1` from unwrap `res? + 1`
          int depth = 0;
          for (int k = p->current + 2; k < p->count; k++) {
              PxTokenType tt = p->tokens[k].type;
              if (tt == TOKEN_LEFT_PAREN || tt == TOKEN_LEFT_BRACKET || tt == TOKEN_LEFT_BRACE) {
                  depth++;
              } else if (tt == TOKEN_RIGHT_PAREN || tt == TOKEN_RIGHT_BRACKET || tt == TOKEN_RIGHT_BRACE) {
                  if (depth == 0) break;
                  depth--;
              } else if (depth == 0 && (tt == TOKEN_SEMICOLON || tt == TOKEN_COMMA || tt == TOKEN_EOF)) {
                  break;
              } else if (depth == 0 && tt == TOKEN_COLON) {
                  isUnwrap = false;
                  break;
              }
          }
      }
      
      if (isUnwrap) {
          advance(p);
          expr = createUnwrapExpr(expr, previous(p).line, 0);
      } else {
          break;
      }
    } else {
      break;
    }
  }

  return expr;
}

// Unescape a double-quoted string literal body (SPEC.md: \n \t \r \" \\ \0).
// Unknown escapes keep both characters (e.g. "\d" stays backslash+d),
// preserving regex patterns and Windows paths written with single
// backslashes. Template literals already unescape separately.
static char* unescapeStringLiteral(const char* start, int len, int* outLen) {
    char* out = (char*)malloc((size_t)len + 1);
    if (!out) { if (outLen) *outLen = 0; return NULL; }
    int o = 0;
    for (int i = 0; i < len; i++) {
        char c = start[i];
        if (c == '\\' && i + 1 < len) {
            char e = start[i + 1];
            switch (e) {
                case 'n': out[o++] = '\n'; i++; continue;
                case 't': out[o++] = '\t'; i++; continue;
                case 'r': out[o++] = '\r'; i++; continue;
                case '"': out[o++] = '"'; i++; continue;
                case '\\': out[o++] = '\\'; i++; continue;
                case '0': out[o++] = '\0'; i++; continue;
                default:
                    out[o++] = c;
                    out[o++] = e;
                    i++;
                    continue;
            }
        }
        out[o++] = c;
    }
    out[o] = '\0';
    if (outLen) *outLen = o;
    return out;
}
// {k: v for var in iterable if cond} desugars like list
// comprehensions (SPEC.md section 4.3), building a dictionary
// with $compr_dict[key] = value per accepted element.
static Expr *buildDictComprehension(Expr *key, Expr *value, const char *varName,
                                    Expr *iterable, Expr *condition,
                                    int line) {
    const char *DICT = "$compr_dict";
    const char *ITER = "$compr_iter";
    const char *INDEX = "$compr_index";

    StmtList *body = createStmtList();
    appendStmt(body, createVarDeclStmt(DICT, createDictionaryExpr(createDictPairList(), line, 0), false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(ITER, iterable, false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(INDEX, createLiteralExpr(NUMBER_VAL(0), line, 0), false, false, 0, line, 0));

    ExprList *lenArgs = createExprList();
    appendExpr(lenArgs, createVariableExpr(ITER, line, 0));
    Expr *loopCond = createBinaryExpr(createVariableExpr(INDEX, line, 0), "<",
        createCallExpr(createVariableExpr("len", line, 0), lenArgs, line, 0),
        line, 0);

    StmtList *loopBody = createStmtList();
    appendStmt(loopBody, createVarDeclStmt(varName,
        createIndexExpr(createVariableExpr(ITER, line, 0),
                        createVariableExpr(INDEX, line, 0), line, 0),
        false, false, 0, line, 0));
    appendStmt(loopBody, createExpressionStmt(
        createAssignExpr(INDEX,
            createBinaryExpr(createVariableExpr(INDEX, line, 0), "+",
                             createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0),
            line, 0), line, 0));

    Stmt *setStmt = createExpressionStmt(
        createSetIndexExpr(createVariableExpr(DICT, line, 0), key, value, line, 0),
        line, 0);
    if (condition) {
        StmtList *thenBody = createStmtList();
        appendStmt(thenBody, setStmt);
        appendStmt(loopBody, createIfStmt(condition, createBlockStmt(thenBody, line, 0), NULL, line, 0));
    } else {
        appendStmt(loopBody, setStmt);
    }

    appendStmt(body, createWhileStmt(loopCond, createBlockStmt(loopBody, line, 0), line, 0));
    appendStmt(body, createReturnStmt(createVariableExpr(DICT, line, 0), line, 0));

    Expr *lambda = createLambdaExpr(createStringList(), body, line, 0);
    return createCallExpr(lambda, createExprList(), line, 0);
}

// a..b (and a..=b inclusive) desugar to a loop building
// [a, a+1, ..., b) with both bounds evaluated once into
// hidden locals (SPEC.md section 4.3). Range binds at unary
// level, tighter than + and -: parenthesize (1..n + 1) as
// 1..(n + 1) when the bound is a compound expression.
static Expr *buildRangeExpr(Expr *lo, Expr *hi, bool inclusive, int line) {
    const char *LO = "$range_lo";
    const char *HI = "$range_hi";
    const char *RES = "$range_res";
    const char *I = "$range_i";

    StmtList *body = createStmtList();
    appendStmt(body, createVarDeclStmt(LO, lo, false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(HI, hi, false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(RES, createListExpr(createExprList(), line, 0), false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(I, createVariableExpr(LO, line, 0), false, false, 0, line, 0));

    Expr *loopCond = createBinaryExpr(createVariableExpr(I, line, 0),
        inclusive ? "<=" : "<",
        createVariableExpr(HI, line, 0), line, 0);

    StmtList *loopBody = createStmtList();
    ExprList *pushArgs = createExprList();
    appendExpr(pushArgs, createVariableExpr(RES, line, 0));
    appendExpr(pushArgs, createVariableExpr(I, line, 0));
    appendStmt(loopBody, createExpressionStmt(
        createCallExpr(createVariableExpr("push", line, 0), pushArgs, line, 0), line, 0));
    appendStmt(loopBody, createExpressionStmt(
        createAssignExpr(I,
            createBinaryExpr(createVariableExpr(I, line, 0), "+",
                             createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0),
            line, 0), line, 0));

    appendStmt(body, createWhileStmt(loopCond, createBlockStmt(loopBody, line, 0), line, 0));
    appendStmt(body, createReturnStmt(createVariableExpr(RES, line, 0), line, 0));

    Expr *lambda = createLambdaExpr(createStringList(), body, line, 0);
    return createCallExpr(lambda, createExprList(), line, 0);
}

// Default parameter values: func f(a, b = <expr>) desugars to a
// prologue prepended to the body —
//   if ($argCount <= 1) { b = <expr>; }
// — so defaults are evaluated per call, only when the caller
// omitted the argument, and may reference earlier parameters.
// (OP_GET_ARG_COUNT reads CallFrame.argCount.) A required
// parameter after a defaulted one is a parse error, matching
// Python: positional omission could never supply it.
static StmtList *applyDefaultParams(Parser *p, StringList *names, ExprList *defaults, StmtList *body, int line, const char *variadicName) {
  if (!defaults) return body;
  bool seenDefault = false;
  bool anyDefault = false;
  for (int i = 0; i < defaults->count; i++) {
    if (defaults->items[i] != NULL) {
      seenDefault = true;
      anyDefault = true;
    } else if (seenDefault && names && i < names->count &&
               !(variadicName && i == names->count - 1 &&
                 strcmp(names->items[i], variadicName) == 0)) {
      char msg[256];
      snprintf(msg, sizeof(msg), "Required parameter '%s' cannot follow a parameter with a default value.", names->items[i]);
      parserError(p, msg);
    }
  }
  if (!body || !anyDefault) return body;
  StmtList *out = createStmtList();
  for (int i = 0; i < defaults->count; i++) {
    Expr *def = defaults->items[i];
    if (!def) continue;
    Expr *cond = createBinaryExpr(createArgCountExpr(line, 0), "<=",
                                  createLiteralExpr(NUMBER_VAL((double)i), line, 0), line, 0);
    StmtList *thenBody = createStmtList();
    appendStmt(thenBody, createExpressionStmt(
        createAssignExpr(names->items[i], def, line, 0), line, 0));
    // Ownership of def moved into the prologue assign; leave a
    // placeholder literal behind so paramDefaults keeps its
    // parallel shape for codegen minArity counting and both
    // lists can be freed without double-freeing the expression.
    defaults->items[i] = createLiteralExpr(NULL_VAL, line, 0);
    appendStmt(out, createIfStmt(cond, createBlockStmt(thenBody, line, 0), NULL, line, 0));
  }
  for (int i = 0; i < body->count; i++) {
    appendStmt(out, body->items[i]);
  }
  // Statements moved to the new list; free only the old shell
  // (struct + items array), never the statements themselves.
  FREE_ARRAY(&vm, Stmt *, body->items, body->capacity);
  FREE(&vm, StmtList, body);
  return out;
}

// [value for var in iterable if cond] desugars to an
// immediately-invoked lambda (SPEC.md section 4.3):
//   (func() {
//     let $compr_iter = <iterable>;
//     let $compr_result = [];
//     let $compr_index = 0;
//     while ($compr_index < len($compr_iter)) {
//       let var = $compr_iter[$compr_index];
//       $compr_index = $compr_index + 1;
//       if (<cond>) { push($compr_result, value); }
//     }
//     return $compr_result;
//   })()
// The $-prefixed names cannot be written by users, so they never
// collide with user variables, and the fresh lambda frame keeps
// slot allocation independent of surrounding temporaries (which
// a direct bytecode lowering inside arbitrary expressions
// cannot guarantee).
static Expr *buildListComprehension(Expr *value, const char *varName,
                                    Expr *iterable, Expr *condition,
                                    int line) {
    const char *ITER = "$compr_iter";
    const char *RESULT = "$compr_result";
    const char *INDEX = "$compr_index";

    StmtList *body = createStmtList();
    appendStmt(body, createVarDeclStmt(ITER, iterable, false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(RESULT, createListExpr(createExprList(), line, 0), false, false, 0, line, 0));
    appendStmt(body, createVarDeclStmt(INDEX, createLiteralExpr(NUMBER_VAL(0), line, 0), false, false, 0, line, 0));

    ExprList *lenArgs = createExprList();
    appendExpr(lenArgs, createVariableExpr(ITER, line, 0));
    Expr *loopCond = createBinaryExpr(createVariableExpr(INDEX, line, 0), "<",
        createCallExpr(createVariableExpr("len", line, 0), lenArgs, line, 0),
        line, 0);

    StmtList *loopBody = createStmtList();
    appendStmt(loopBody, createVarDeclStmt(varName,
        createIndexExpr(createVariableExpr(ITER, line, 0),
                        createVariableExpr(INDEX, line, 0), line, 0),
        false, false, 0, line, 0));
    appendStmt(loopBody, createExpressionStmt(
        createAssignExpr(INDEX,
            createBinaryExpr(createVariableExpr(INDEX, line, 0), "+",
                             createLiteralExpr(NUMBER_VAL(1), line, 0), line, 0),
            line, 0), line, 0));

    ExprList *pushArgs = createExprList();
    appendExpr(pushArgs, createVariableExpr(RESULT, line, 0));
    appendExpr(pushArgs, value);
    Stmt *pushStmt = createExpressionStmt(
        createCallExpr(createVariableExpr("push", line, 0), pushArgs, line, 0),
        line, 0);
    if (condition) {
        StmtList *thenBody = createStmtList();
        appendStmt(thenBody, pushStmt);
        appendStmt(loopBody, createIfStmt(condition, createBlockStmt(thenBody, line, 0), NULL, line, 0));
    } else {
        appendStmt(loopBody, pushStmt);
    }

    appendStmt(body, createWhileStmt(loopCond, createBlockStmt(loopBody, line, 0), line, 0));
    appendStmt(body, createReturnStmt(createVariableExpr(RESULT, line, 0), line, 0));

    Expr *lambda = createLambdaExpr(createStringList(), body, line, 0);
    return createCallExpr(lambda, createExprList(), line, 0);
}

static Expr *primary(Parser *p) {
  if (match(p, 1, TOKEN_SPAWN)) {
    // spawn <expr>: the runtime is synchronous, so this simply
    // evaluates its operand (actor construction is already
    // immediate; there are no fibers to launch it onto). It
    // exists so documented examples (`let c = spawn Counter();`)
    // run as written. Delegating to unary() keeps postfix calls
    // binding to the operand: spawn Counter() constructs.
    return unary(p);
  }

  if (match(p, 1, TOKEN_COMPTIME)) {
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after 'comptime'.");
    StmtList *body = block(p);
    return createComptimeExpr(body, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_SANITIZE)) {
    consume(p, TOKEN_LEFT_PAREN, "Expect '(' after sanitize.");
    Expr *val = expression(p);
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after sanitize expression.");
    return createSanitizeExpr(val, previous(p).line, 0); 
  }
  
  if (match(p, 1, TOKEN_ENCRYPT)) {
      consume(p, TOKEN_LEFT_PAREN, "Expect '(' after encrypt.");
      Expr *val = expression(p);
      consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after encrypt expression.");
      // Optional 'using <key>' parsing could be added here
      return createCryptoExpr(val, true, previous(p).line, 0);
  }
  
  if (match(p, 1, TOKEN_DECRYPT)) {
      consume(p, TOKEN_LEFT_PAREN, "Expect '(' after decrypt.");
      Expr *val = expression(p);
      consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after decrypt expression.");
      return createCryptoExpr(val, false, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_FALSE)) return createLiteralExpr(BOOL_VAL(false), previous(p).line, 0);
  if (match(p, 1, TOKEN_TRUE)) return createLiteralExpr(BOOL_VAL(true), previous(p).line, 0);
  if (match(p, 1, TOKEN_NULL)) {
    return createLiteralExpr(NULL_VAL, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_NUMBER)) {
    Token token = previous(p);
    char *numStr = tokenToString(token);
    double value = strtod(numStr, NULL);
    // Record float spelling (0.0, 1e3) so the type checker can
    // keep it FLOAT; the double value alone cannot distinguish
    // 0 from 0.0. Hex spellings (if any) are integers.
    bool isFloat = false;
    if (!(numStr[0] == '0' && (numStr[1] == 'x' || numStr[1] == 'X'))) {
      isFloat = strpbrk(numStr, ".eE") != NULL;
    }
    free(numStr);
    Expr *lit = createLiteralExpr(NUMBER_VAL(value), token.line, 0);
    lit->as.literal.isFloatLiteral = isFloat;
    return lit;
  }

  if (match(p, 1, TOKEN_STRING)) {
    Token token = previous(p);
    // Extract string without quotes, processing escape sequences
    // promised by SPEC.md (newline/tab/CR/quote/backslash/NUL escapes).
    // Previously the raw bytes were copied verbatim.
    // raw bytes were copied, so "a\nb" had length 4 and escapes like
    // \" only worked by accident in the scanner.
    int len = token.length - 2;
    int unescapedLen = 0;
    char *str = unescapeStringLiteral(token.start + 1, len, &unescapedLen);
    if (!str) { parserError(p, "Out of memory in string literal."); return NULL; }
    Expr *expr =
        createLiteralExpr(OBJ_VAL(copyString(str, unescapedLen)), token.line, 0);
    free(str);
    return expr;
  }

  if (match(p, 1, TOKEN_TEMPLATE_STRING)) {
    Token token = previous(p);
    const char *start = token.start + 1;
    const char *end = token.start + token.length - 1;
    ExprList *parts = createExprList();

    const char *current = start;
    size_t bufCap = 256;
    char *buffer = (char *)malloc(bufCap);
    int bufLen = 0;

    while (current < end && buffer != NULL) {
      if (bufLen + 4 > (int)bufCap) {
        size_t newCap = bufCap * 2;
        char *newBuf = (char *)realloc(buffer, newCap);
        if (!newBuf) break;
        buffer = newBuf;
        bufCap = newCap;
      }
      if (*current == '\\') {
        if (current + 1 < end && *(current + 1) == '$' && current + 2 < end && *(current + 2) == '{') {
          buffer[bufLen++] = '$';
          buffer[bufLen++] = '{';
          current += 3;
          continue;
        } else if (current + 1 < end && *(current + 1) == '`') {
          buffer[bufLen++] = '`';
          current += 2;
          continue;
        } else if (current + 1 < end && *(current + 1) == 'n') {
          buffer[bufLen++] = '\n';
          current += 2;
          continue;
        } else if (current + 1 < end && *(current + 1) == 't') {
          buffer[bufLen++] = '\t';
          current += 2;
          continue;
        } else if (current + 1 < end && *(current + 1) == 'r') {
          buffer[bufLen++] = '\r';
          current += 2;
          continue;
        } else if (current + 1 < end && *(current + 1) == '\\') {
          buffer[bufLen++] = '\\';
          current += 2;
          continue;
        }
      }

      if (*current == '$' && current + 1 < end && *(current + 1) == '{') {
        if (bufLen > 0) {
          buffer[bufLen] = '\0';
          appendExpr(parts, createLiteralExpr(OBJ_VAL(copyString(buffer, bufLen)), token.line, 0));
          bufLen = 0;
        }
        current += 2; // Skip ${

        const char *exprStart = current;
        int braces = 1;
        bool inStr = false;
        char strQuote = 0;
        while (current < end && braces > 0) {
          if (inStr) {
            if (*current == strQuote && *(current - 1) != '\\') inStr = false;
          } else {
            if (*current == '"' || *current == '\'') { inStr = true; strQuote = *current; }
            else if (*current == '{') braces++;
            else if (*current == '}') {
              braces--;
              if (braces == 0) break;
            }
          }
          current++;
        }

        int exprLen = (int)(current - exprStart);
        char *exprCode = (char *)malloc((size_t)exprLen + 1);
        if (exprCode) {
          memcpy(exprCode, exprStart, (size_t)exprLen);
          exprCode[exprLen] = '\0';

          Scanner subScanner;
          initScanner(&subScanner, exprCode);
          int subCap = 64;
          int subCount = 0;
          Token *subTokens = (Token *)malloc(sizeof(Token) * (size_t)subCap);
          if (subTokens) {
            for (;;) {
              if (subCount + 1 >= subCap) {
                int newSubCap = subCap * 2;
                Token *grown = (Token *)realloc(subTokens, sizeof(Token) * (size_t)newSubCap);
                if (!grown) break;
                subTokens = grown;
                subCap = newSubCap;
              }
              Token t = scanToken(&subScanner);
              subTokens[subCount++] = t;
              if (t.type == TOKEN_EOF) break;
            }
            if (subCount == 0 || subTokens[subCount - 1].type != TOKEN_EOF) {
              Token eofTok;
              eofTok.type = TOKEN_EOF;
              eofTok.start = "";
              eofTok.length = 0;
              eofTok.line = token.line;
              eofTok.column = 0;
              subTokens[subCount++] = eofTok;
            }
            Parser subParser;
            initParser(&subParser, subTokens, subCount, exprCode);
            Expr *interpolatedExpr = expression(&subParser);
            if (interpolatedExpr) {
              appendExpr(parts, interpolatedExpr);
            }
            free(subTokens);
          }
          free(exprCode);
        }

        if (current < end && *current == '}') current++; // Skip closing }
        continue;
      }

      buffer[bufLen++] = *current++;
    }

    if (buffer && (bufLen > 0 || parts->count == 0)) {
      buffer[bufLen] = '\0';
      appendExpr(parts, createLiteralExpr(OBJ_VAL(copyString(buffer, bufLen)), token.line, 0));
    }
    free(buffer);

    return createTemplateLiteralExpr(parts, token.line, token.column);
  }



  if (match(p, 1, TOKEN_THIS)) {
      return createThisExpr(previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_SUPER)) {
      Token keyword = previous(p);
      consume(p, TOKEN_DOT, "Expect '.' after 'super'.");
      Token method = consume(p, TOKEN_IDENTIFIER, "Expect superclass method name.");
      char *methodName = tokenToString(method);
      Expr *expr = createSuperExpr(methodName, keyword.line, 0);
      free(methodName);
      return expr;
  }

  if (match(p, 1, TOKEN_NEW)) {
      Token keyword = previous(p);
      // createNewExpr expects an Expr* for the class/callee
      // Parse the class name (or expression evaluating to class)
      // Usually "new Identifier(args)" or "new Identifier"
      // Let's assume syntax: new Primary() or new Primary
      // Using call() logic but starting with primary?
      // Actually standard: new CallExpr
      // Parse primary for class
      Expr *clazz = primary(p); // Recursive primary? `new Foo` -> variable `Foo`
      
      SpreadList args;
      spreadListInit(&args);
      if (match(p, 1, TOKEN_LEFT_PAREN)) {
           if (!check(p, TOKEN_RIGHT_PAREN)) {
             do {
               bool argSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
                 spreadListPush(&args, expression(p), argSpread);
             } while (match(p, 1, TOKEN_COMMA));
           }
           consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after arguments.");
      }
      
      if (spreadListAnySpread(&args)) {
        // new Cls(...xs) == $call_spread(Cls, [...xs]): EXPR_NEW
        // compiles to a plain call on the class anyway.
        Expr *argList = buildSpreadListExpr(&args, keyword.line);
        Expr *spreadNew = buildInternalCall2("$call_spread", keyword.line, clazz, argList);
        spreadListFree(&args);
        return spreadNew;
      }
      ExprList *plainArgs = createExprList();
      for (int i = 0; i < args.count; i++) appendExpr(plainArgs, args.items[i]);
      spreadListFree(&args);
      return createNewExpr(clazz, plainArgs, keyword.line, 0);
  }

  if (match(p, 1, TOKEN_IDENTIFIER) || isUiSoftIdent(p, peek(p).type)) {
    Token token = isUiSoftIdent(p, peek(p).type) ? advance(p) : previous(p);
    char *name = tokenToString(token);
    Expr *expr = createVariableExpr(name, token.line, 0);
    free(name);
    return expr;
  }

  if (match(p, 1, TOKEN_LEFT_PAREN)) {
    Expr *expr = expression(p);
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')'.");
    return createGroupingExpr(expr, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_LEFT_BRACKET)) {
    int startLine = previous(p).line;
    SpreadList elems;
    spreadListInit(&elems);
    if (!check(p, TOKEN_RIGHT_BRACKET)) {
      bool firstSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
      Expr *firstElement = expression(p);
      if (match(p, 1, TOKEN_FOR)) {
        if (firstSpread) {
          parserError(p, "Spread elements are not allowed in comprehensions.");
        }
        int compLine = previous(p).line;
        Token varTok;
        if (check(p, TOKEN_IDENTIFIER)) {
          varTok = advance(p);
        } else {
          parserError(p, "Expect loop variable name in comprehension.");
          varTok = peek(p);
        }
        char *varName = tokenToString(varTok);
        consume(p, TOKEN_IN, "Expect 'in' after the comprehension variable.");
        Expr *iterable = expression(p);
        Expr *condition = NULL;
        if (match(p, 1, TOKEN_IF)) {
          condition = expression(p);
        }
        if (check(p, TOKEN_FOR)) {
          parserError(p, "Only one 'for' clause is supported in a comprehension; nest comprehensions instead.");
        }
        consume(p, TOKEN_RIGHT_BRACKET, "Expect ']' to close comprehension.");
        Expr *compExpr = buildListComprehension(firstElement, varName, iterable, condition, compLine);
        free(varName);
        spreadListFree(&elems);
        return compExpr;
      }
      spreadListPush(&elems, firstElement, firstSpread);
      while (match(p, 1, TOKEN_COMMA)) {
        bool elemSpread = match(p, 1, TOKEN_DOT_DOT_DOT);
        spreadListPush(&elems, expression(p), elemSpread);
      }
    }
    consume(p, TOKEN_RIGHT_BRACKET, "Expect ']'.");
    
    if (spreadListAnySpread(&elems)) {
      // Spread present: never a tensor literal; build via natives.
      Expr *spreadExpr = buildSpreadListExpr(&elems, startLine);
      spreadListFree(&elems);
      return spreadExpr;
    }
    ExprList *elements = createExprList();
    for (int i = 0; i < elems.count; i++) appendExpr(elements, elems.items[i]);
    spreadListFree(&elems);

    // Check if this list is actually a tensor literal
    if (isTensorCandidate(elements)) {
        int dims[16];
        int dimCount = 0;
        if (isValidTensorDimensions(elements, dims, &dimCount)) {
            // This is a valid tensor literal!
            // Create the list expression, but mark it with tensor metadata
            Expr *listExpr = createListExpr(elements, startLine, 0);
            
            // Store tensor dimensions in the type info (using name field as a marker)
            listExpr->inferredType.kind = TYPE_UNKNOWN;  // We don't have TYPE_TENSOR in TypeKind
            char tensorMarker[256];
            snprintf(tensorMarker, sizeof(tensorMarker), "__TENSOR__%d", dimCount);
            listExpr->inferredType.name = strdup(tensorMarker);
            listExpr->inferredType.paramCount = dimCount;
            listExpr->inferredType.paramCount = dimCount;
            
            // Store dimensions temporarily (we'll use this in bytecode gen)
            // NOTE: This is a bit of a hack, but works for now
            // In a production system, we'd extend the AST to have proper tensor support
            
            return listExpr;
        }
    }
    
    // Regular list
    return createListExpr(elements, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_LEFT_BRACE)) {
    int dictLine = previous(p).line;
    SpreadDict entries;
    spreadDictInit(&entries);
    if (!check(p, TOKEN_RIGHT_BRACE)) {
      if (match(p, 1, TOKEN_DOT_DOT_DOT)) {
        spreadDictPush(&entries, NULL, expression(p), true);
        while (match(p, 1, TOKEN_COMMA)) {
          parseSpreadDictEntry(p, &entries);
        }
      } else {
      Expr *firstKey = expression(p);
      consume(p, TOKEN_COLON, "Expect ':'.");
      Expr *firstValue = expression(p);
      if (match(p, 1, TOKEN_FOR)) {
        int compLine = previous(p).line;
        Token varTok;
        if (check(p, TOKEN_IDENTIFIER)) {
          varTok = advance(p);
        } else {
          parserError(p, "Expect loop variable name in comprehension.");
          varTok = peek(p);
        }
        char *varName = tokenToString(varTok);
        consume(p, TOKEN_IN, "Expect 'in' after the comprehension variable.");
        Expr *iterable = expression(p);
        Expr *condition = NULL;
        if (match(p, 1, TOKEN_IF)) {
          condition = expression(p);
        }
        if (check(p, TOKEN_FOR)) {
          parserError(p, "Only one 'for' clause is supported in a comprehension; nest comprehensions instead.");
        }
        consume(p, TOKEN_RIGHT_BRACE, "Expect '}' to close comprehension.");
        Expr *compExpr = buildDictComprehension(firstKey, firstValue, varName, iterable, condition, compLine);
        free(varName);
        spreadDictFree(&entries);
        return compExpr;
      }
      spreadDictPush(&entries, firstKey, firstValue, false);
      while (match(p, 1, TOKEN_COMMA)) {
        parseSpreadDictEntry(p, &entries);
      }
      }
    }
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");
    if (spreadDictAnySpread(&entries)) {
      Expr *spreadExpr = buildSpreadDictExpr(&entries, dictLine);
      spreadDictFree(&entries);
      return spreadExpr;
    }
    DictPairList *pairs = createDictPairList();
    for (int i = 0; i < entries.count; i++) {
      appendDictPair(pairs, entries.keys[i], entries.values[i]);
    }
    spreadDictFree(&entries);
    return createDictionaryExpr(pairs, previous(p).line, 0);
  }

  if (match(p, 1, TOKEN_FUNC)) {
    int line = previous(p).line;
    consume(p, TOKEN_LEFT_PAREN, "Expect '(' after 'func'.");
    StringList *parameters = createStringList();
    ExprList *paramDefaults = createExprList();
    char *variadicName = NULL;
    if (!check(p, TOKEN_RIGHT_PAREN)) {
      do {
        if (tryParseVariadicParam(p, parameters, NULL, paramDefaults, &variadicName)) break;
        Token paramTok = consume(p, TOKEN_IDENTIFIER, "Expect parameter name.");
        char *paramName = tokenToString(paramTok);
        appendString(parameters, paramName);
        free(paramName);
        if (match(p, 1, TOKEN_COLON)) {
          advance(p);
        }
        Expr *defaultExpr = NULL;
        if (match(p, 1, TOKEN_EQUAL)) {
          defaultExpr = expression(p);
        }
        appendExpr(paramDefaults, defaultExpr);
      } while (match(p, 1, TOKEN_COMMA));
    }
    consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after parameters.");
    if (match(p, 1, TOKEN_COLON)) {
      advance(p);
    }
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before function body.");
    StmtList *body = block(p);
    body = applyDefaultParams(p, parameters, paramDefaults, body, line, variadicName);
    Expr *lambdaExpr = createLambdaExpr(parameters, body, line, 0);
    lambdaExpr->as.lambda.variadicName = variadicName;
    lambdaExpr->as.lambda.paramDefaults = paramDefaults;
    return lambdaExpr;
  }

  parserError(p, "Expect expression.");
  // Recovery literal instead of NULL: callers (assignment,
  // list literals, binary chains) assume non-NULL. The parse
  // has already failed (hadError), so this node never runs.
  return createLiteralExpr(NULL_VAL, p->current > 0 ? previous(p).line : 0, 0);
}

static Stmt *policyDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect policy name.");
    char *name = tokenToString(nameTok);
    
    consume(p, TOKEN_FOR, "Expect 'for' after policy name.");
    Token targetTok = consume(p, TOKEN_IDENTIFIER, "Expect target construct (e.g., User, DB).");
    char *target = tokenToString(targetTok);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    StmtList *rules = block(p); 
    
    Stmt *stmt = createPolicyDeclStmt(name, target, rules, keyword.line, 0);
    free(name);
    free(target);
    return stmt;
}

static Stmt *nodeDecl(Parser *p) {
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect node name.");
    char *name = tokenToString(nameTok);
    
    StringList *caps = NULL;
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    // Simplified: Parse body or capabilities...
    while(!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        advance(p); // Skip content for stub
    }
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}'.");

    Stmt *stmt = createNodeDeclStmt(name, caps, nameTok.line, 0);
    free(name);
    return stmt;
}

static Stmt *distributedDecl(Parser *p) {
    // distributed type Ledger { ... }
    consume(p, TOKEN_TYPE_KW, "Expect 'type' after distributed.");
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect type name.");
    char *name = tokenToString(nameTok);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    StmtList *fields = block(p); // Reusing block parsing for fields/methods
    
    Stmt *stmt = createDistributedDeclStmt(name, fields, nameTok.line, 0);
    free(name);
    return stmt;
}

static Stmt *modelDecl(Parser *p) {
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect model name.");
    char *name = tokenToString(nameTok);
    
    char *arch = NULL;
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{'.");
    StmtList *body = block(p);
    
    Stmt *stmt = createModelDeclStmt(name, arch, body, nameTok.line, 0);
    free(name);
    return stmt;
}

static Stmt *quantumStmt(Parser *p) {
    Token keyword = previous(p);
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after quantum.");
    StmtList *body = block(p);
    return createQuantumBlockStmt(body, keyword.line, 0);
}

static Stmt *gpuStmt(Parser *p) {
    Token keyword = previous(p);
    char *kernelName = NULL;
    
    if (match(p, 1, TOKEN_KERNEL)) {
        Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect kernel name.");
        kernelName = tokenToString(nameTok);
    }
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after gpu (kernel ...).");
    StmtList *body = block(p);
    
    Stmt *stmt = createGPUBlockStmt(kernelName, body, keyword.line, 0);
    if(kernelName) free(kernelName);
    return stmt;
}

static Stmt *verifyStmt(Parser *p) {
    Token keyword = previous(p);
    Token identityTok = consume(p, TOKEN_IDENTIFIER, "Expect identity name after 'verify'.");
    char *identityName = tokenToString(identityTok);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' after verify identity.");
    StmtList *body = block(p);
    
    Stmt *stmt = createVerifyStmt(identityName, body, keyword.line, 0);
    free(identityName);
    return stmt;
}

static Stmt *tensorDecl(Parser *p) {
    int line = previous(p).line;
    consume(p, TOKEN_LESS, "Expect '<' after tensor.");
    
    Token typeTok = consume(p, TOKEN_IDENTIFIER, "Expect tensor type.");
    char *dataType = tokenToString(typeTok);
    
    consume(p, TOKEN_COMMA, "Expect ',' after type.");
    
    int *dims = NULL;
    int dimCount = 0;
    int dimCap = 0;
    
    do {
        Token numTok = consume(p, TOKEN_NUMBER, "Expect dimension size.");
        char *numStr = tokenToString(numTok);
        int dim = atoi(numStr);
        free(numStr);
        
        if (dimCount + 1 > dimCap) {
            int oldCap = dimCap;
            dimCap = GROW_CAPACITY(oldCap);
            dims = GROW_ARRAY(&vm, int, dims, oldCap, dimCap);
        }
        dims[dimCount++] = dim;
        
        // Check for 'x' separator
        if (check(p, TOKEN_IDENTIFIER) && peek(p).length == 1 && peek(p).start[0] == 'x') {
            advance(p); // Consume 'x'
            continue;
        } else {
            break;
        }

    } while (true);
    
    consume(p, TOKEN_GREATER, "Expect '>' after dimensions.");

    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect tensor name.");
    char *name = tokenToString(nameTok);
    
    consume(p, TOKEN_EQUAL, "Expect '='.");
    
    Expr *initializer = expression(p);
    
    consume(p, TOKEN_SEMICOLON, "Expect ';'.");
    
    Stmt *stmt = createTensorDeclStmt(name, dataType, dims, dimCount, initializer, line, 0);
    FREE_ARRAY(&vm, int, dims, dimCap);
    free(dataType);
    free(name);
    return stmt;
}

static Stmt *contextDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect context name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before context body.");
    
    StmtList *layers = createStmtList();
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        if (match(p, 1, TOKEN_LAYER)) {
            appendStmt(layers, layerDecl(p));
        } else {
            parserError(p, "Only layer declarations are allowed inside context.");
            advance(p);
        }
    }
    
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}' after context body.");
    Stmt *stmt = createContextDeclStmt(name, layers, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *layerDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameToken = consume(p, TOKEN_IDENTIFIER, "Expect layer name.");
    char *name = tokenToString(nameToken);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before layer body.");
    
    StmtList *methods = createStmtList();
    while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
        // Optional `override` modifier (contextual keyword: the
        // scanner emits a plain identifier).
        if (check(p, TOKEN_IDENTIFIER)) {
            Token t = peek(p);
            if (t.length == 8 && memcmp(t.start, "override", 8) == 0) {
                advance(p);
            }
        }
        if (match(p, 1, TOKEN_FUNC)) {
            appendStmt(methods, funcDecl(p, "method", false, ACCESS_PUBLIC, false, false, NULL));
        } else if (match(p, 1, TOKEN_ASYNC)) {
            consume(p, TOKEN_FUNC, "Expect 'func' after 'async'.");
            appendStmt(methods, funcDecl(p, "method", true, ACCESS_PUBLIC, false, false, NULL));
        } else {
            parserError(p, "Only function declarations are allowed inside layer.");
            advance(p);
        }
    }
    
    consume(p, TOKEN_RIGHT_BRACE, "Expect '}' after layer body.");
    Stmt *stmt = createLayerDeclStmt(name, methods, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *activateStmt(Parser *p) {
    Token keyword = previous(p);
    bool hasParen = match(p, 1, TOKEN_LEFT_PAREN);
    
    Token contextToken = consume(p, TOKEN_IDENTIFIER, "Expect context name to activate.");
    char *contextName = tokenToString(contextToken);
    
    if (hasParen) {
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after context name.");
    }
    
    Expr *contextExpr = createVariableExpr(contextName, contextToken.line, 0);
    
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before activation block.");
    StmtList *body = block(p);
    
    Stmt *stmt = createActivateStmt(contextExpr, body, keyword.line, 0);
    free(contextName);
    return stmt;
}

static Stmt *uiAppDecl(Parser *p) {
    Token keyword = previous(p);
    // App/Window names may be soft keywords (Main, ...) in UI code.
    Token nameTok;
    if (check(p, TOKEN_IDENTIFIER) || isIdentLikeKeyword(peek(p).type) ||
        peek(p).type == TOKEN_UI_MAIN) {
        nameTok = advance(p);
    } else {
        nameTok = consume(p, TOKEN_IDENTIFIER, "Expect App name.");
    }
    char *name = tokenToString(nameTok);
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before App body.");
    StmtList *body = block(p);
    Stmt *stmt = createUIAppStmt(name, body, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *uiWindowDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameTok;
    if (check(p, TOKEN_IDENTIFIER) || isIdentLikeKeyword(peek(p).type) ||
        peek(p).type == TOKEN_UI_MAIN) {
        nameTok = advance(p);
    } else {
        nameTok = consume(p, TOKEN_IDENTIFIER, "Expect Window name.");
    }
    char *name = tokenToString(nameTok);
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before Window body.");
    StmtList *body = block(p);
    Stmt *stmt = createUIWindowStmt(name, body, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *uiStateDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect state variable name.");
    char *name = tokenToString(nameTok);
    Expr *initializer = NULL;
    if (match(p, 1, TOKEN_EQUAL)) {
        initializer = expression(p);
    }
    consume(p, TOKEN_SEMICOLON, "Expect ';' after state declaration.");
    Stmt *stmt = createUIStateStmt(name, initializer, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *uiActionDecl(Parser *p) {
    Token keyword = previous(p);
    Token nameTok = consume(p, TOKEN_IDENTIFIER, "Expect action name.");
    char *name = tokenToString(nameTok);
    consume(p, TOKEN_LEFT_BRACE, "Expect '{' before action body.");
    StmtList *body = block(p);
    Stmt *stmt = createUIActionStmt(name, body, keyword.line, 0);
    free(name);
    return stmt;
}

static Stmt *uiComponentDecl(Parser *p) {
    Token tagTok = previous(p);
    char *tag = tokenToString(tagTok);
    DictPairList *props = createDictPairList();
    
    if (match(p, 1, TOKEN_LEFT_PAREN)) {
        if (!check(p, TOKEN_RIGHT_PAREN)) {
            do {
                Expr *key = expression(p);
                consume(p, TOKEN_COLON, "Expect ':'.");
                Expr *value = expression(p);
                appendDictPair(props, key, value);
            } while (match(p, 1, TOKEN_COMMA));
        }
        consume(p, TOKEN_RIGHT_PAREN, "Expect ')' after properties.");
    }

    StmtList *children = NULL;
    if (match(p, 1, TOKEN_LEFT_BRACE)) {
        // Component children: statements/components like block(),
        // plus bare expression children (text content such as
        // `{ "Hello" }`, `{ visitorCount }`, or
        // `{ "Build " + name }`) terminated by ';' or by the
        // closing brace with no semicolon.
        if (!enterDepth(p)) {
            children = createStmtList();
        } else {
            children = createStmtList();
            while (!check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
                int prevCurrent = p->current;
                PxTokenType tt = peek(p).type;
                if (tt == TOKEN_STRING || tt == TOKEN_NUMBER ||
                    tt == TOKEN_IDENTIFIER) {
                    Expr *e = expression(p);
                    appendStmt(children, createExpressionStmt(e, e ? e->line : tagTok.line, 0));
                    if (!match(p, 1, TOKEN_SEMICOLON) &&
                        !check(p, TOKEN_RIGHT_BRACE)) {
                        parserError(p, "Expect ';' or '}' after component child.");
                    }
                } else {
                    Stmt *decl = declaration(p);
                    if (p->panicMode) {
                        freeStmt(decl);
                        synchronize(p);
                    } else if (decl) {
                        appendStmt(children, decl);
                    }
                }
                if (p->current == prevCurrent && !check(p, TOKEN_RIGHT_BRACE) && !isAtEnd(p)) {
                    advance(p);
                }
            }
            consume(p, TOKEN_RIGHT_BRACE, "Expect '}' after component children.");
            p->depth--;
        }
    } else if (!check(p, TOKEN_RIGHT_BRACE)) {
        // Bodiless component. A following ';' is consumed for the
        // usual `Icon(...);` form; directly before the parent's
        // '}' no terminator is needed (`{ Icon(...) }`).
        consume(p, TOKEN_SEMICOLON, "Expect ';' or '{' after component.");
    }

    Stmt *stmt = createUIComponentStmt(tag, props, children, tagTok.line, 0);
    free(tag);
    return stmt;
}

