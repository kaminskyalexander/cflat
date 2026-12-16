class Instruction;
class GenericInstruction;
class Register;
class RegisterClass;
class OperandFlag<string spelling> {
  string Spelling = spelling;
}

def MOV32ri     : Instruction;
def MOV64ri     : Instruction;
def MOVSX64rr32 : Instruction;
def MOV32rm     : Instruction;
def MOV64rm     : Instruction;
def MOV32mr     : Instruction;
def MOV64mr     : Instruction;
def LEA64r      : Instruction;
def NEG32r      : Instruction;
def NEG64r      : Instruction;
def ADD32rr     : Instruction;
def SUB32rr     : Instruction;
def SUB64rr     : Instruction;
def SAR64ri     : Instruction;
def SHL32ri     : Instruction;
def IMUL32rr    : Instruction;
def CDQ         : Instruction;
def IDIV32r     : Instruction;
def CMP32rr     : Instruction;
def CMP64rr     : Instruction;
def JCC_1       : Instruction;
def JMP_1       : Instruction;
def RET         : Instruction;
def COPY        : GenericInstruction;

def ADJCALLSTACKDOWN64  : Instruction;
def CALL64pcrel32       : Instruction;
def ADJCALLSTACKUP64    : Instruction;

def EAX         : Register;
def RAX         : Register;
def EDI         : Register;
def ESI         : Register;
def EDX         : Register;
def ECX         : Register;
def R8D         : Register;
def R9D         : Register;
def RDI         : Register;
def RSI         : Register;
def RDX         : Register;
def RCX         : Register;
def R8          : Register;
def R9          : Register;
def RSP         : Register;
def SSP         : Register;
def GR32        : RegisterClass;
def GR64        : RegisterClass;
def GR64_NOSP   : RegisterClass;

def PLT : OperandFlag<"x86-plt">; // procedure linkage table
