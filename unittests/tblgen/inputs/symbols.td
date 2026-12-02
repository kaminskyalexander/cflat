class Symbol;
class Terminal : Symbol;
class Nonterminal : Symbol;

def END : Terminal;
def WORD : Terminal;
def COMMA : Terminal;
def SEMI : Terminal;
def root : Nonterminal;
def prefix : Nonterminal;
def middle : Nonterminal;
def tail : Nonterminal;
