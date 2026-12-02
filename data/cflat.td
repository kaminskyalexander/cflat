class Symbol;

class Terminal<string tokenName> : Symbol {
  string TokenName = tokenName;
}

class Nonterminal : Symbol;

class Grammar<Nonterminal start, Terminal end> {
  Nonterminal Start = start;
  Terminal End = end;
}

class Production<Nonterminal lhs, list<Symbol> rhs> {
  Nonterminal LHS = lhs;
  list<Symbol> RHS = rhs;
}

def END             : Terminal<"End">;
def IDENTIFIER      : Terminal<"Identifier">;
def NUMBER          : Terminal<"Number">;
def INT             : Terminal<"Int">;
def VOID            : Terminal<"Void">;
def IF              : Terminal<"If">;
def ELSE            : Terminal<"Else">;
def WHILE           : Terminal<"While">;
def RETURN          : Terminal<"Return">;
def NULL            : Terminal<"Null">;
def L_PAREN         : Terminal<"LParen">;
def R_PAREN         : Terminal<"RParen">;
def L_BRACE         : Terminal<"LBrace">;
def R_BRACE         : Terminal<"RBrace">;
def COMMA           : Terminal<"Comma">;
def SEMI            : Terminal<"Semi">;
def ASSIGN          : Terminal<"Assign">;
def EQUAL           : Terminal<"Equal">;
def NOT_EQUAL       : Terminal<"NotEqual">;
def LESS            : Terminal<"Less">;
def LESS_EQUAL      : Terminal<"LessEqual">;
def GREATER         : Terminal<"Greater">;
def GREATER_EQUAL   : Terminal<"GreaterEqual">;
def PLUS            : Terminal<"Plus">;
def MINUS           : Terminal<"Minus">;
def STAR            : Terminal<"Star">;
def SLASH           : Terminal<"Slash">;
def PERCENT         : Terminal<"Percent">;
def AMP             : Terminal<"Amp">;

def program         : Nonterminal;
def functions       : Nonterminal;
def function        : Nonterminal;
def parameters      : Nonterminal;
def parameter_list  : Nonterminal;
def parameter       : Nonterminal;
def type            : Nonterminal;
def declarations    : Nonterminal;
def declaration     : Nonterminal;
def statements      : Nonterminal;
def statement       : Nonterminal;
def else_clause     : Nonterminal;
def condition       : Nonterminal;
def comparison      : Nonterminal;
def expression      : Nonterminal;
def term            : Nonterminal;
def unary           : Nonterminal;
def primary         : Nonterminal;
def arguments       : Nonterminal;
def argument_list   : Nonterminal;

def CFlatGrammar : Grammar<program, END>;

def ProgramStart        : Production<program, [functions]>;
def FirstFunction       : Production<functions, [function]>;
def AppendFunction      : Production<functions, [functions, function]>;
def FunctionDefinition  : Production<function,
    [INT, IDENTIFIER, L_PAREN, parameters, R_PAREN,
     L_BRACE, declarations, statements, RETURN, expression, SEMI, R_BRACE]>;

def NoParameters        : Production<parameters, []>;
def VoidParameters      : Production<parameters, [VOID]>;
def SomeParameters      : Production<parameters, [parameter_list]>;
def FirstParameter      : Production<parameter_list, [parameter]>;
def AppendParameter     : Production<parameter_list, [parameter_list, COMMA, parameter]>;
def ParameterDefinition : Production<parameter, [type, IDENTIFIER]>;
def IntType             : Production<type, [INT]>;
def PtrType             : Production<type, [INT, STAR]>;

def NoDeclarations      : Production<declarations, []>;
def AppendDeclaration   : Production<declarations, [declarations, declaration]>;
def Declaration         : Production<declaration, [type, IDENTIFIER, ASSIGN, expression, SEMI]>;

def NoStatements        : Production<statements, []>;
def AppendStatement     : Production<statements, [statements, statement]>;
def Assignment          : Production<statement, [expression, ASSIGN, expression, SEMI]>;
def ExpressionStatement : Production<statement, [expression, SEMI]>;
def IfStatement         : Production<statement, [IF, L_PAREN, condition, R_PAREN, L_BRACE, statements, R_BRACE, else_clause]>;
def NoElse              : Production<else_clause, []>;
def ElseBody            : Production<else_clause, [ELSE, L_BRACE, statements, R_BRACE]>;
def WhileStatement      : Production<statement, [WHILE, L_PAREN, condition, R_PAREN, L_BRACE, statements, R_BRACE]>;

def Compare             : Production<condition, [expression, comparison, expression]>;
def Equal               : Production<comparison, [EQUAL]>;
def NotEqual            : Production<comparison, [NOT_EQUAL]>;
def Less                : Production<comparison, [LESS]>;
def LessEqual           : Production<comparison, [LESS_EQUAL]>;
def Greater             : Production<comparison, [GREATER]>;
def GreaterEqual        : Production<comparison, [GREATER_EQUAL]>;

def Add                 : Production<expression, [expression, PLUS, term]>;
def Subtract            : Production<expression, [expression, MINUS, term]>;
def TermExpression      : Production<expression, [term]>;
def Multiply            : Production<term, [term, STAR, unary]>;
def Divide              : Production<term, [term, SLASH, unary]>;
def Remainder           : Production<term, [term, PERCENT, unary]>;
def UnaryTerm           : Production<term, [unary]>;
def AddressOf           : Production<unary, [AMP, unary]>;
def Dereference         : Production<unary, [STAR, unary]>;
def Negate              : Production<unary, [MINUS, unary]>;
def Positive            : Production<unary, [PLUS, unary]>;
def PrimaryUnary        : Production<unary, [primary]>;
def Number              : Production<primary, [NUMBER]>;
def Null                : Production<primary, [NULL]>;
def Variable            : Production<primary, [IDENTIFIER]>;
def Call                : Production<primary, [IDENTIFIER, L_PAREN, arguments, R_PAREN]>;
def Group               : Production<primary, [L_PAREN, expression, R_PAREN]>;

def NoArguments         : Production<arguments, []>;
def SomeArguments       : Production<arguments, [argument_list]>;
def FirstArgument       : Production<argument_list, [expression]>;
def AppendArgument      : Production<argument_list, [argument_list, COMMA, expression]>;
