// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// The IR itself, consisting of a number of enums and structs.

use super::instruction;
use super::reflection;
use super::util;
use std::collections::{HashMap, HashSet};
use std::hash::{Hash, Hasher};

// Strong types for ids that refer to constants, registers, variables, types etc.  They are used to
// look information up in different tables.  In all cases, 0 means no applicable ID.
#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct RegisterId {
    pub id: u32,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct ConstantId {
    pub id: u32,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct VariableId {
    pub id: u32,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct FunctionId {
    pub id: u32,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct TypeId {
    pub id: u32,
}

impl TypeId {
    pub fn is_scalar(self) -> bool {
        self.id <= TYPE_ID_YUV_CSC_STANDARD.id
    }

    pub fn is_vector(self) -> bool {
        (TYPE_ID_VEC2.id..=TYPE_ID_BVEC4.id).contains(&self.id)
    }

    pub fn is_matrix(self) -> bool {
        (TYPE_ID_MAT2.id..=TYPE_ID_MAT4.id).contains(&self.id)
    }

    pub fn get_vector_size(self) -> Option<u32> {
        if self.is_vector() { Some((self.id - TYPE_ID_VEC2.id) % 3 + 2) } else { None }
    }

    // Given a matrix, vector or scalar type id, retrieves the scalar type of its components, or
    // None for non-basic types (structs, arrays, images, pointers).
    pub fn get_scalar_type(self) -> Option<TypeId> {
        if self.is_scalar() {
            Some(self)
        } else if (TYPE_ID_VEC2.id..=TYPE_ID_VEC4.id).contains(&self.id) || self.is_matrix() {
            Some(TYPE_ID_FLOAT)
        } else if (TYPE_ID_IVEC2.id..=TYPE_ID_IVEC4.id).contains(&self.id) {
            Some(TYPE_ID_INT)
        } else if (TYPE_ID_UVEC2.id..=TYPE_ID_UVEC4.id).contains(&self.id) {
            Some(TYPE_ID_UINT)
        } else if (TYPE_ID_BVEC2.id..=TYPE_ID_BVEC4.id).contains(&self.id) {
            Some(TYPE_ID_BOOL)
        } else {
            None
        }
    }
}

// Fixed enums for faster type lookup
// Note: if more types are added here or the values are changed, adjust MAX_PREDEFINED_TYPE_ID.
// TODO(http://anglebug.com/349994211): In the future, we can duplicate the reserved ids in an
// enum, so that static types, autogen'ed symbols etc already know their (type) ids.
pub const TYPE_ID_VOID: TypeId = TypeId { id: 0 };
pub const TYPE_ID_FLOAT: TypeId = TypeId { id: 1 };
pub const TYPE_ID_INT: TypeId = TypeId { id: 2 };
pub const TYPE_ID_UINT: TypeId = TypeId { id: 3 };
pub const TYPE_ID_BOOL: TypeId = TypeId { id: 4 };
pub const TYPE_ID_ATOMIC_COUNTER: TypeId = TypeId { id: 5 };
pub const TYPE_ID_YUV_CSC_STANDARD: TypeId = TypeId { id: 6 };
// Note: vector type ids must be consecutive
pub const TYPE_ID_VEC2: TypeId = TypeId { id: 7 };
pub const TYPE_ID_VEC3: TypeId = TypeId { id: 8 };
pub const TYPE_ID_VEC4: TypeId = TypeId { id: 9 };
pub const TYPE_ID_IVEC2: TypeId = TypeId { id: 10 };
pub const TYPE_ID_IVEC3: TypeId = TypeId { id: 11 };
pub const TYPE_ID_IVEC4: TypeId = TypeId { id: 12 };
pub const TYPE_ID_UVEC2: TypeId = TypeId { id: 13 };
pub const TYPE_ID_UVEC3: TypeId = TypeId { id: 14 };
pub const TYPE_ID_UVEC4: TypeId = TypeId { id: 15 };
pub const TYPE_ID_BVEC2: TypeId = TypeId { id: 16 };
pub const TYPE_ID_BVEC3: TypeId = TypeId { id: 17 };
pub const TYPE_ID_BVEC4: TypeId = TypeId { id: 18 };
// Note: matrix type ids must be consecutive in rows, then columns
pub const TYPE_ID_MAT2: TypeId = TypeId { id: 19 };
pub const TYPE_ID_MAT2X3: TypeId = TypeId { id: 20 };
pub const TYPE_ID_MAT2X4: TypeId = TypeId { id: 21 };
pub const TYPE_ID_MAT3X2: TypeId = TypeId { id: 22 };
pub const TYPE_ID_MAT3: TypeId = TypeId { id: 23 };
pub const TYPE_ID_MAT3X4: TypeId = TypeId { id: 24 };
pub const TYPE_ID_MAT4X2: TypeId = TypeId { id: 25 };
pub const TYPE_ID_MAT4X3: TypeId = TypeId { id: 26 };
pub const TYPE_ID_MAT4: TypeId = TypeId { id: 27 };
pub const MAX_PREDEFINED_TYPE_ID: u32 = TYPE_ID_MAT4.id;

// Fixed enums for bool constants to avoid tracking whether they are defined or not, plus other
// constants for convenience.
// Note: if more constants are added here or the values are changed, adjust
// MAX_PREDEFINED_CONSTANT_ID.
pub const CONSTANT_ID_FALSE: ConstantId = ConstantId { id: 0 };
pub const CONSTANT_ID_TRUE: ConstantId = ConstantId { id: 1 };
pub const CONSTANT_ID_FLOAT_ZERO: ConstantId = ConstantId { id: 2 };
pub const CONSTANT_ID_FLOAT_ONE: ConstantId = ConstantId { id: 3 };
pub const CONSTANT_ID_FLOAT_NEGATIVE_ONE: ConstantId = ConstantId { id: 4 };
pub const CONSTANT_ID_FLOAT_HALF: ConstantId = ConstantId { id: 5 };
pub const CONSTANT_ID_INT_ZERO: ConstantId = ConstantId { id: 6 };
pub const CONSTANT_ID_INT_ONE: ConstantId = ConstantId { id: 7 };
pub const CONSTANT_ID_UINT_ZERO: ConstantId = ConstantId { id: 8 };
pub const CONSTANT_ID_UINT_ONE: ConstantId = ConstantId { id: 9 };
pub const CONSTANT_ID_YUV_CSC_ITU601: ConstantId = ConstantId { id: 10 };
pub const CONSTANT_ID_YUV_CSC_ITU601_FULL_RANGE: ConstantId = ConstantId { id: 11 };
pub const CONSTANT_ID_YUV_CSC_ITU709: ConstantId = ConstantId { id: 12 };
const MAX_PREDEFINED_CONSTANT_ID: u32 = CONSTANT_ID_YUV_CSC_ITU709.id;

// Typed variant of the above constants.
pub const TYPED_CONSTANT_ID_FALSE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_FALSE, TYPE_ID_BOOL, Precision::NotApplicable);
pub const TYPED_CONSTANT_ID_TRUE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_TRUE, TYPE_ID_BOOL, Precision::NotApplicable);
pub const TYPED_CONSTANT_ID_FLOAT_ZERO: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_FLOAT_ZERO, TYPE_ID_FLOAT, Precision::Low);
pub const TYPED_CONSTANT_ID_FLOAT_ONE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_FLOAT_ONE, TYPE_ID_FLOAT, Precision::Low);
pub const TYPED_CONSTANT_ID_FLOAT_NEGATIVE_ONE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_FLOAT_NEGATIVE_ONE, TYPE_ID_FLOAT, Precision::Low);
pub const TYPED_CONSTANT_ID_FLOAT_HALF: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_FLOAT_HALF, TYPE_ID_FLOAT, Precision::Low);
pub const TYPED_CONSTANT_ID_INT_ZERO: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_INT_ZERO, TYPE_ID_INT, Precision::Low);
pub const TYPED_CONSTANT_ID_INT_ONE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_INT_ONE, TYPE_ID_INT, Precision::Low);
pub const TYPED_CONSTANT_ID_UINT_ZERO: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_UINT_ZERO, TYPE_ID_UINT, Precision::Low);
pub const TYPED_CONSTANT_ID_UINT_ONE: TypedId =
    TypedId::from_constant_id(CONSTANT_ID_UINT_ONE, TYPE_ID_UINT, Precision::Low);
pub const TYPED_CONSTANT_ID_YUV_CSC_ITU601: TypedId = TypedId::from_constant_id(
    CONSTANT_ID_YUV_CSC_ITU601,
    TYPE_ID_YUV_CSC_STANDARD,
    Precision::NotApplicable,
);
pub const TYPED_CONSTANT_ID_YUV_CSC_ITU601_FULL_RANGE: TypedId = TypedId::from_constant_id(
    CONSTANT_ID_YUV_CSC_ITU601_FULL_RANGE,
    TYPE_ID_YUV_CSC_STANDARD,
    Precision::NotApplicable,
);
pub const TYPED_CONSTANT_ID_YUV_CSC_ITU709: TypedId = TypedId::from_constant_id(
    CONSTANT_ID_YUV_CSC_ITU709,
    TYPE_ID_YUV_CSC_STANDARD,
    Precision::NotApplicable,
);

// IR names are stored as raw bytes rather than `str`/`String` to avoid UTF-8 validation.  In
// practice they contain ASCII identifiers (see `Name::new`).
pub type IrStr = [u8];
pub type IrString = Vec<u8>;

// Prefixes used for symbols.
pub const USER_VARIABLE_PREFIX: &IrStr = b"_u";
pub const USER_BLOCK_PREFIX: &IrStr = b"_b";
pub const TEMP_VARIABLE_PREFIX: &IrStr = b"t";
pub const TEMP_FUNCTION_PREFIX: &IrStr = b"f";
pub const TEMP_STRUCT_PREFIX: &IrStr = b"s";
pub const TEMP_STRUCT_FIELD_PREFIX: &IrStr = b"m";

// An ID that can be referred to by an operand of an instruction.
#[derive(Copy, Clone, Eq, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum Id {
    Register(RegisterId),
    Constant(ConstantId),
    Variable(VariableId),
}

impl Id {
    pub const fn new_register(id: RegisterId) -> Id {
        Id::Register(id)
    }
    pub const fn new_constant(id: ConstantId) -> Id {
        Id::Constant(id)
    }
    pub const fn new_variable(id: VariableId) -> Id {
        Id::Variable(id)
    }

    pub fn is_register(&self) -> bool {
        matches!(self, Id::Register(_))
    }
    pub fn is_constant(&self) -> bool {
        matches!(self, Id::Constant(_))
    }
    pub fn is_variable(&self) -> bool {
        matches!(self, Id::Variable(_))
    }

    pub fn get_register(&self) -> RegisterId {
        match self {
            &Id::Register(id) => id,
            _ => {
                panic!("Internal error: unexpected non-register id");
            }
        }
    }

    pub fn get_if_constant(&self) -> Option<ConstantId> {
        match self {
            &Id::Constant(id) => Some(id),
            _ => None,
        }
    }

    pub fn get_constant(&self) -> ConstantId {
        match self {
            &Id::Constant(id) => id,
            _ => {
                panic!("Internal error: unexpected non-constant id");
            }
        }
    }

    pub fn get_variable(&self) -> VariableId {
        match self {
            &Id::Variable(id) => id,
            _ => {
                panic!("Internal error: unexpected non-variable id");
            }
        }
    }
}

#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct TypedId {
    pub id: Id,
    pub type_id: TypeId,
    pub precision: Precision,
}

impl TypedId {
    pub const fn new(id: Id, type_id: TypeId, precision: Precision) -> TypedId {
        TypedId { id, type_id, precision }
    }

    pub const fn from_constant_id(
        id: ConstantId,
        type_id: TypeId,
        precision: Precision,
    ) -> TypedId {
        TypedId { id: Id::new_constant(id), type_id, precision }
    }
    pub const fn from_typed_constant_id(constant_id: TypedConstantId) -> TypedId {
        TypedId {
            id: Id::new_constant(constant_id.id),
            type_id: constant_id.type_id,
            precision: constant_id.precision,
        }
    }

    pub const fn from_register_id(register_id: TypedRegisterId) -> TypedId {
        TypedId {
            id: Id::new_register(register_id.id),
            type_id: register_id.type_id,
            precision: register_id.precision,
        }
    }

    pub fn as_register_id(&self) -> TypedRegisterId {
        TypedRegisterId {
            id: self.id.get_register(),
            type_id: self.type_id,
            precision: self.precision,
        }
    }

    pub fn from_bool_variable_id(ir_meta: &mut IRMeta, id: VariableId) -> TypedId {
        Self::new(
            Id::new_variable(id),
            ir_meta.get_pointer_type_id(TYPE_ID_BOOL),
            Precision::NotApplicable,
        )
    }

    pub fn from_variable_id(ir_meta: &IRMeta, id: VariableId) -> TypedId {
        let variable = ir_meta.get_variable(id);
        Self::new(Id::new_variable(id), variable.type_id, variable.precision)
    }

    // Replace id with whatever it is aliasing (if any).  The precision is retained, and the type
    // should match the alias already.
    pub fn dealias(&mut self, alias_map: &HashMap<RegisterId, Id>) {
        if let Id::Register(register_id) = self.id {
            alias_map.get(&register_id).inspect(|&mapped| {
                self.id = *mapped;
            });
        }
    }
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum UnaryOpCode {
    // Get the array length of a pointer.  The result is an `int` per GLSL.
    //   %result = ArrayLength %ptr
    ArrayLength, // The parameter is a pointer

    // Calculate -operand.
    //   %result = Negate %operand
    Negate,

    // Calculate !operand.
    //   %result = LogicalNot %operand
    LogicalNot,

    // Calculate ~operand
    //   %result = BitwiseNot %operand
    BitwiseNot,

    // Calculate ++operand, --operand, operand++ and operand--.  The operand must be a pointer.
    //   %result = PrefixIncrement %operand
    //   %result = PrefixDecrement %operand
    //   %result = PostfixIncrement %operand
    //   %result = PostfixDecrement %operand
    PrefixIncrement,
    PrefixDecrement,
    PostfixIncrement,
    PostfixDecrement,

    // Unary built-ins with the same name in GLSL
    Radians,
    Degrees,
    Sin,
    Cos,
    Tan,
    Asin,
    Acos,
    Atan,
    Sinh,
    Cosh,
    Tanh,
    Asinh,
    Acosh,
    Atanh,
    Exp,
    Log,
    Exp2,
    Log2,
    Sqrt,
    Inversesqrt,
    Abs,
    Sign,
    Floor,
    Trunc,
    Round,
    RoundEven,
    Ceil,
    Fract,
    Isnan,
    Isinf,
    FloatBitsToInt,
    FloatBitsToUint,
    IntBitsToFloat,
    UintBitsToFloat,
    PackSnorm2x16,
    PackHalf2x16,
    UnpackSnorm2x16,
    UnpackHalf2x16,
    PackUnorm2x16,
    UnpackUnorm2x16,
    PackUnorm4x8,
    PackSnorm4x8,
    UnpackUnorm4x8,
    UnpackSnorm4x8,
    Length,
    Normalize,
    Transpose,
    Determinant,
    Inverse,
    Any,
    All,
    Not,
    BitfieldReverse,
    BitCount,
    FindLSB,
    FindMSB,
    DFdx,
    DFdy,
    Fwidth,
    InterpolateAtCentroid,
    AtomicCounter,          // The parameter is a pointer
    AtomicCounterIncrement, // The parameter is a pointer
    AtomicCounterDecrement, // The parameter is a pointer
    ImageSize,
    PixelLocalLoadANGLE,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BinaryOpCode {
    // Calculate operand1 + operand2.
    //   %result = Add %operand1 %operand2
    Add,
    // Calculate operand1 - operand2.
    //   %result = Sub %operand1 %operand2
    Sub,
    // Calculate operand1 * operand2.
    //   %result = Mul %operand1 %operand2
    Mul,
    // Calculate operand1 * operand2, where operand1 is a float vector and operand2 is a scalar.
    //   %result = VectorTimesScalar %operand1 %operand2
    VectorTimesScalar,
    // Calculate operand1 * operand2, where operand1 is a matrix and operand2 is a scalar.
    //   %result = MatrixTimesScalar %operand1 %operand2
    MatrixTimesScalar,
    // Calculate operand1 * operand2, where operand1 is a vector and operand2 is a matrix.
    //   %result = VectorTimesMatrix %operand1 %operand2
    VectorTimesMatrix,
    // Calculate operand1 * operand2, where operand1 is a matrix and operand2 is a vector.
    //   %result = MatrixTimesVector %operand1 %operand2
    MatrixTimesVector,
    // Calculate operand1 * operand2, where operand1 is a matrix and operand2 is a matrix.
    //   %result = MatrixTimesMatrix %operand1 %operand2
    MatrixTimesMatrix,

    // Calculate operand1 / operand2.
    //   %result = Div %operand1 %operand2
    Div,
    // Calculate operand1 % operand2.
    //   %result = IMod %operand1 %operand2
    IMod,

    // Calculate operand1 ^^ operand2.
    //   %result = LogicalXor %operand1 %operand2
    LogicalXor,

    // Calculate operand1 == operand2.
    //   %result = Equal %operand1 %operand2
    Equal,
    // Calculate operand1 != operand2.
    //   %result = NotEqual %operand1 %operand2
    NotEqual,
    // Calculate operand1 < operand2.
    //   %result = LessThan %operand1 %operand2
    LessThan,
    // Calculate operand1 > operand2.
    //   %result = GreaterThan %operand1 %operand2
    GreaterThan,
    // Calculate operand1 <= operand2.
    //   %result = LessThanEqual %operand1 %operand2
    LessThanEqual,
    // Calculate operand1 >= operand2.
    //   %result = GreaterThanEqual %operand1 %operand2
    GreaterThanEqual,

    // Calculate operand1 << operand2.
    //   %result = BitShiftLeft %operand1 %operand2
    BitShiftLeft,
    // Calculate operand1 >> operand2.
    //   %result = BitShiftRight %operand1 %operand2
    BitShiftRight,
    // Calculate operand1 | operand2.
    //   %result = BitwiseOr %operand1 %operand2
    BitwiseOr,
    // Calculate operand1 ^ operand2.
    //   %result = BitwiseXor %operand1 %operand2
    BitwiseXor,
    // Calculate operand1 & operand2.
    //   %result = BitwiseAnd %operand1 %operand2
    BitwiseAnd,

    // Binary built-ins with the same name in GLSL
    Atan,
    Pow,
    Mod,
    Min,
    Max,
    Step,
    Modf,  // Second parameter is a pointer
    Frexp, // Second paarameter is a pointer
    Ldexp,
    Distance,
    Dot,
    Cross,
    Reflect,
    MatrixCompMult,
    OuterProduct,
    LessThanVec,
    LessThanEqualVec,
    GreaterThanVec,
    GreaterThanEqualVec,
    EqualVec,
    NotEqualVec,
    InterpolateAtSample,
    InterpolateAtOffset,
    AtomicAdd,      // First parameter is a pointer
    AtomicMin,      // First parameter is a pointer
    AtomicMax,      // First parameter is a pointer
    AtomicAnd,      // First parameter is a pointer
    AtomicOr,       // First parameter is a pointer
    AtomicXor,      // First parameter is a pointer
    AtomicExchange, // First parameter is a pointer
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BuiltInOpCode {
    // GLSL built-ins with the same name.  Most built-ins with one or two parameters are found in
    // UnaryOpCode and BinaryOpCode, but the ones with any other number of parameters are placed
    // here, as well as a few that don't really fit a "unary" or "binary" built-in.  Texture
    // sampling built-ins are specially handled in `OpCode`.
    Clamp,
    Mix,
    Smoothstep,
    Fma,
    Faceforward,
    Refract,
    BitfieldExtract,
    BitfieldInsert,
    UaddCarry,    // The third parameter is a pointer
    UsubBorrow,   // The third parameter is a pointer
    UmulExtended, // The third and fourth parameters are pointers
    ImulExtended, // The third and fourth parameters are pointers
    TextureSize,
    TextureQueryLod,
    TexelFetch,
    TexelFetchOffset,
    Rgb2Yuv,
    Yuv2Rgb,
    AtomicCompSwap, // The first parameter is a pointer
    ImageStore,
    ImageLoad,
    ImageAtomicAdd,
    ImageAtomicMin,
    ImageAtomicMax,
    ImageAtomicAnd,
    ImageAtomicOr,
    ImageAtomicXor,
    ImageAtomicExchange,
    ImageAtomicCompSwap,
    PixelLocalStoreANGLE,
    MemoryBarrier,
    MemoryBarrierAtomicCounter,
    MemoryBarrierBuffer,
    MemoryBarrierImage,
    // Note: barrier() semantics in CS and TCS are different.
    Barrier,
    MemoryBarrierShared,
    GroupMemoryBarrier,
    EmitVertex,
    EndPrimitive,

    // Vulkan GLSL built-in
    SubpassLoad,

    // Desktop GLSL built-ins
    BeginInvocationInterlockNV,
    EndInvocationInterlockNV,
    BeginFragmentShaderOrderingINTEL,
    BeginInvocationInterlockARB,
    EndInvocationInterlockARB,

    // MSL built-in
    NumSamples,
    SamplePosition,
    InterpolateAtCenter,
    LoopForwardProgress,
    Saturate,

    // WGSL built-ins.  These are implemented by helper functions written directly in the
    // generated WGSL.
    //
    // Converts a value loaded from a uniform block field (or an element or field thereof) whose
    // type was changed by `transform::wgsl::rewrite_uniform_layouts` (e.g. an array of bools
    // stored as an array of u32s) back to the original type, which is the result type.  The
    // original type is an array or struct.
    //   %result = ConvertFromUniformLayout %value
    ConvertFromUniformLayout,
    // Fractional and whole/exponent parts of WGSL `modf(x)` and `frexp(x)` (`modf(x).fract`,
    // `modf(x).whole`, `frexp(x).fract`, `frexp(x).exp`).
    ModfFract,
    ModfWhole,
    FrexpFract,
    FrexpExp,
    // TODO(http://anglebug.com/349994211): We could add one op for each internal function call
    // (EOpCallInternalRawFunction).  Won't be needed for SPIR-V, but maybe for others.  Ideally,
    // they should all be converted to something that can be represented in the IR instead, but
    // basically they could be added here as some form of built-in.
}

impl BuiltInOpCode {
    // Normally, a built-in with all-constant parameters can be constant folded.  That is true for
    // all opcodes in UnaryOpCode and BinaryOpCode, but BuiltInOpCode has a few exceptions, such as
    // barriers (no arguments) or SamplePosition (an MSL built-in).
    pub fn may_const_fold(&self) -> bool {
        match self {
            BuiltInOpCode::Clamp
            | BuiltInOpCode::Mix
            | BuiltInOpCode::Smoothstep
            | BuiltInOpCode::Fma
            | BuiltInOpCode::Faceforward
            | BuiltInOpCode::Refract
            | BuiltInOpCode::BitfieldExtract
            | BuiltInOpCode::BitfieldInsert
            | BuiltInOpCode::Rgb2Yuv
            | BuiltInOpCode::Yuv2Rgb => true,
            BuiltInOpCode::UaddCarry
            | BuiltInOpCode::UsubBorrow
            | BuiltInOpCode::UmulExtended
            | BuiltInOpCode::ImulExtended
            | BuiltInOpCode::TextureSize
            | BuiltInOpCode::TextureQueryLod
            | BuiltInOpCode::TexelFetch
            | BuiltInOpCode::TexelFetchOffset
            | BuiltInOpCode::AtomicCompSwap
            | BuiltInOpCode::ImageStore
            | BuiltInOpCode::ImageLoad
            | BuiltInOpCode::ImageAtomicAdd
            | BuiltInOpCode::ImageAtomicMin
            | BuiltInOpCode::ImageAtomicMax
            | BuiltInOpCode::ImageAtomicAnd
            | BuiltInOpCode::ImageAtomicOr
            | BuiltInOpCode::ImageAtomicXor
            | BuiltInOpCode::ImageAtomicExchange
            | BuiltInOpCode::ImageAtomicCompSwap
            | BuiltInOpCode::PixelLocalStoreANGLE
            | BuiltInOpCode::MemoryBarrier
            | BuiltInOpCode::MemoryBarrierAtomicCounter
            | BuiltInOpCode::MemoryBarrierBuffer
            | BuiltInOpCode::MemoryBarrierImage
            | BuiltInOpCode::Barrier
            | BuiltInOpCode::MemoryBarrierShared
            | BuiltInOpCode::GroupMemoryBarrier
            | BuiltInOpCode::EmitVertex
            | BuiltInOpCode::EndPrimitive
            | BuiltInOpCode::SubpassLoad
            | BuiltInOpCode::BeginInvocationInterlockNV
            | BuiltInOpCode::EndInvocationInterlockNV
            | BuiltInOpCode::BeginFragmentShaderOrderingINTEL
            | BuiltInOpCode::BeginInvocationInterlockARB
            | BuiltInOpCode::EndInvocationInterlockARB
            | BuiltInOpCode::NumSamples
            | BuiltInOpCode::SamplePosition
            | BuiltInOpCode::InterpolateAtCenter
            | BuiltInOpCode::LoopForwardProgress
            | BuiltInOpCode::Saturate
            | BuiltInOpCode::ConvertFromUniformLayout
            | BuiltInOpCode::ModfFract
            | BuiltInOpCode::ModfWhole
            | BuiltInOpCode::FrexpFract
            | BuiltInOpCode::FrexpExp => false,
        }
    }
}

// `texture*()` built-ins have many variants.  To reduce chances of mistakes, the variants are
// specifically spelled out with named arguments.
#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum TextureOpCode {
    Implicit { is_proj: bool, offset: Option<TypedId> },
    Compare { compare: TypedId },
    Lod { is_proj: bool, lod: TypedId, offset: Option<TypedId> },
    CompareLod { compare: TypedId, lod: TypedId },
    Bias { is_proj: bool, bias: TypedId, offset: Option<TypedId> },
    CompareBias { compare: TypedId, bias: TypedId },
    Grad { is_proj: bool, dx: TypedId, dy: TypedId, offset: Option<TypedId> },
    Gather { offset: Option<TypedId> },
    GatherComponent { component: TypedId, offset: Option<TypedId> },
    GatherRef { refz: TypedId, offset: Option<TypedId> },
}

// The opcode of an instruction together with its possible operands.  The `result`, if applicable,
// is always specified in the `Instruction` struct.
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum OpCode {
    // A special op to indicate that a register is an input to a merge block.  Not to be used
    // directly in blocks, this instruction is a marker for the global list of instructions in
    // `IRMeta::instructions`.
    MergeInput,

    // Discard the fragment (fragment shader only).
    //   Discard
    Discard,
    // Return from the function, optionally with one value.
    //   Return [%value]
    Return(Option<TypedId>),
    // Break from a loop or switch.
    //   Break
    Break,
    // Continue a loop.
    //   Continue
    Continue,
    // Passthrough from one case label to the next.
    //   Passthrough
    Passthrough,
    // Jump to next block, effectively concatenating it with the current block.
    //   NextBlock
    NextBlock,
    // Jump to merge block, optionally with one value.
    //   Merge [%value]
    Merge(Option<TypedId>),
    // Jump to a branch of if/else.
    //   If %condition
    If(TypedId),
    // Marking the beginning of a loop, jumps to the block that evaluates the condition of the
    // loop (which should terminate in a `LoopIf`).  If the condition block's `LoopIf` condition
    // is true, that block jumps to the body of loop or the merge block otherwise.  For and
    // while loops can be distinguished by the presence of a "continue" block in Block.  The
    // body of the loop itself must terminate with `Continue` (if not otherwise terminated
    // with `Break`, `Return`, `Discard`, etc).  The continue block itself, if any, should also
    // terminate with `Continue`, though that's immaterial (as there cannot be any other
    // terminator).   Loop
    Loop,
    // Similarly to `Loop`, marks the beginning of a do-loop.  Unlike `Loop`, the initial jump is
    // to the body of the do-while loop.  The body and condition blocks are similar to `Loop`.
    //   DoLoop
    DoLoop,
    // Jump to beginning of the body of the loop if the condition is true.
    //   LoopIf %condition
    LoopIf(TypedId),
    // Switch based on a condition and jump to any number of blocks based on matching values.  The
    // None value indicates the default block.
    //   Switch %condition %case_values...
    Switch(TypedId, Vec<Option<ConstantId>>),

    // Extract a component of a vector into a scalar.
    //   %result = ExtractVectorComponent %vector %index
    ExtractVectorComponent(TypedId, u32),
    // Extract multiple components of a vector into another vector.
    //   %result = ExtractVectorComponentMulti %vector %indices...
    ExtractVectorComponentMulti(TypedId, Vec<u32>),
    // Extract a component of a vector dynamically.
    //   %result = ExtractVectorComponentDynamic %vector %index
    ExtractVectorComponentDynamic(TypedId, TypedId),
    // Extract a column of a matrix into a vector.
    //   %result = ExtractMatrixColumn %matrix %column
    ExtractMatrixColumn(TypedId, TypedId),
    // Extract a field of a struct.
    //   %result = ExtractStructField %struct %field_index
    ExtractStructField(TypedId, u32),
    // Extract an element of an array.
    //   %result = ExtractArrayElement %array %element_index
    ExtractArrayElement(TypedId, TypedId),

    // Given a vector pointer, create an access to a scalar component.
    //   %result = AccessVectorComponent %vector_ptr %index
    AccessVectorComponent(TypedId, u32),
    // Access multiple components of a vector into another vector.
    //   %result = AccessVectorComponentMulti %vector_ptr %indices...
    AccessVectorComponentMulti(TypedId, Vec<u32>),
    // Access a component of a vector dynamically.
    //   %result = AccessVectorComponentDynamic %vector_ptr %index
    AccessVectorComponentDynamic(TypedId, TypedId),
    // Access a column of a matrix into a vector.
    //   %result = AccessMatrixColumn %matrix_ptr %column
    AccessMatrixColumn(TypedId, TypedId),
    // Access a field of a struct.
    //   %result = AccessStructField %struct_ptr %field_index
    AccessStructField(TypedId, u32),
    // Access an element of an array.
    //   %result = AccessArrayElement %array_ptr %element_index
    AccessArrayElement(TypedId, TypedId),

    // Given a scalar, construct a scalar with a different type (effectively a cast).
    //   %result = ConstructScalarFromScalar %value
    ConstructScalarFromScalar(TypedId),
    // Given a scalar, construct a vector by replicating it.  The basic type is cast if
    // necesseray.   %result = ConstructVectorFromScalar %value
    ConstructVectorFromScalar(TypedId),
    // Given a scalar, construct a matrix where every element is 0 except on the diagonal, which
    // is the given scalar.  The basic type is cast if necessary.
    //   %result = ConstructMatrixFromScalar %value
    ConstructMatrixFromScalar(TypedId),
    // Given a matrix of size AxB, construct a matrix of size NxM as such:
    //
    // * Take C to be the minimum of A and N
    // * Take R to be ghe minimum of B and M
    // * The resulting matrix is the identity matrix of size NxM with the CxR submatrix of the
    //   input matrix superimposed.
    //
    // In effect, this means that if the result matrix is smaller than the input matrix, the
    // result is a submatrix of the input.  If it is larger, it is padded with 1s on the
    // diagonal and 0s elsewhere.
    //   %result = ConstructMatrixFromMatrix %value
    ConstructMatrixFromMatrix(TypedId),
    // Given multiple values, construct a vector/matrix by piecing together components from these
    // values.  The total number of components in the values must match the number of components
    // in the resulting vector.  The basic type is cast if necesseray.
    //   %result = ConstructVectorFromMultiple %values...
    //   %result = ConstructMatrixFromMultiple %values...
    ConstructVectorFromMultiple(Vec<TypedId>),
    ConstructMatrixFromMultiple(Vec<TypedId>),
    // Given values for each field of a struct, construct a value of that struct type.
    //   %result = ConstructStruct %fields...
    ConstructStruct(Vec<TypedId>),
    // Given values for each element of an array, construct a value of that array type.
    //   %result = ConstructArray %fields...
    ConstructArray(Vec<TypedId>),

    // Load from a pointer.
    //   %result = Load %ptr
    Load(TypedId),
    // Assign to a pointer.
    //   Store %ptr %value
    Store(TypedId, TypedId),
    // Create a register alias for another id.  Produced by transformations, makes it possible to
    // make an existing register id use a different value (such as a constant, or another
    // pre-existing register id).
    //  %new = Alias %old
    Alias(TypedId),

    // Call a function, optionally returning a result.
    //   [%result =] Call %function %operands...
    //
    // An operand for an `in` parameter may be either a value or a pointer (for l-values and
    // opaque types); if it is a pointer, its value is read when the call executes.  An operand
    // for an `out` or `inout` parameter is a pointer to an l-value.  The call copies the value in
    // when it executes (`inout`) and copies it out when the callee returns; the callee's
    // parameter is a distinct variable.  If
    // `IRMeta::get_validator_options().call_out_args_are_unaliased_locals`, every
    // `out` or `inout` operand is additionally a whole function-local variable that no other
    // `out` or `inout` operand of the call shares (`util::is_whole_unaliased_local_out_arg`), so
    // that passing a pointer to it is indistinguishable from copy-in copy-out at call execution
    // time.
    //
    // TODO(http://anglebug.com/454016926): ANGLE IR does not enforce the left-to-right
    // evaluation order of arguments required by ESSL 1.00 and 3.00 (section 6.1.1) for user
    // calls, built-ins, or constructors.  `Builder` does not eagerly load l-value `in` arguments
    // or pre-stage `inout` arguments as each argument is parsed, so a later argument with side
    // effects (such as `f(x, x++)` or `vec2(x, x++)`) may mutate a variable before an earlier
    // argument reads it.
    Call(FunctionId, Vec<TypedId>),

    // Common arithmetic, logical and bitwise operations as well as most built-ins are bundled
    // under the following.  This makes it easier to inspect the ids of an instruction by reducing
    // the need for numerous `match` arms.
    //
    // Lots of GLSL built-ins with one or two parameters are also found in these opcodes.
    Unary(UnaryOpCode, TypedId),
    Binary(BinaryOpCode, TypedId, TypedId),

    // GLSL built-ins that aren't a unary or binary operation.  `texture*` built-ins are also
    // separately specified.
    BuiltIn(BuiltInOpCode, Vec<TypedId>),

    // Texture sampling built-ins have a number of variants.  They are represented by the exact
    // parameters they take in the IR.
    //
    //   %result = Texture[Variant] %sampler %coord [%args...]
    Texture(TextureOpCode, TypedId, TypedId),
}

impl OpCode {
    pub fn is_branch(&self) -> bool {
        matches!(
            *self,
            OpCode::Discard
                | OpCode::Return(_)
                | OpCode::Break
                | OpCode::Continue
                | OpCode::Passthrough
                | OpCode::NextBlock
                | OpCode::Merge(_)
                | OpCode::If(_)
                | OpCode::Loop
                | OpCode::DoLoop
                | OpCode::LoopIf(_)
                | OpCode::Switch(_, _)
        )
    }

    pub fn get_if_condition(&self) -> TypedId {
        match self {
            &OpCode::If(id) => id,
            _ => panic!("Internal error: Expected if"),
        }
    }
    pub fn get_loop_condition(&self) -> TypedId {
        match self {
            &OpCode::LoopIf(id) => id,
            _ => panic!("Internal error: Expected loop condition"),
        }
    }
    pub fn get_merge_parameter(&self) -> Option<TypedId> {
        match self {
            &OpCode::Merge(id) => id,
            _ => panic!("Internal error: Expected merge"),
        }
    }
    pub fn get_switch_expression_and_cases(&self) -> (TypedId, &Vec<Option<ConstantId>>) {
        match self {
            OpCode::Switch(id, cases) => (*id, cases),
            _ => panic!("Internal error: Expected switch"),
        }
    }
    pub fn add_switch_case(&mut self, value: Option<ConstantId>) {
        match self {
            OpCode::Switch(_, values) => values.push(value),
            _ => panic!("Internal error: Expected switch"),
        };
    }

    // Whether an instruction is considered to have a side effect.  These instructions must execute
    // exactly once; i.e. cannot be dead-code eliminated even if their result is never used, and
    // cannot be evaluated twice in the generated output.
    //
    // Branch instructions are excluded, as they always have a side effect (flow control).
    pub fn has_side_effect(&self) -> bool {
        matches!(
            self,
            // TODO(http://anglebug.com/349994211): for now, assume every function call has a side
            // effect.  This can be optimized with a prepass going over functions and checking if
            // they have side effect.  AST assumes user functions have side effects, and mostly
            // uses isKnownNotToHaveSideEffects for built-ins, which are separately
            // checked here.  Some internal transformations mark a function as no-side
            // effect, but no real benefit comes from that IMO.  This is probably fine
            // as-is.
            OpCode::Call(..)
            // Instructions that produce a register:
            | OpCode::Unary(UnaryOpCode::PrefixIncrement, _)
            | OpCode::Unary(UnaryOpCode::PrefixDecrement, _)
            | OpCode::Unary(UnaryOpCode::PostfixIncrement, _)
            | OpCode::Unary(UnaryOpCode::PostfixDecrement, _)
            | OpCode::Unary(UnaryOpCode::AtomicCounter, _)
            | OpCode::Unary(UnaryOpCode::AtomicCounterIncrement, _)
            | OpCode::Unary(UnaryOpCode::AtomicCounterDecrement, _)
            | OpCode::Unary(UnaryOpCode::PixelLocalLoadANGLE, _)
            | OpCode::Binary(BinaryOpCode::Modf, _, _)
            | OpCode::Binary(BinaryOpCode::Frexp, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicAdd, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicMin, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicMax, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicAnd, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicOr, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicXor, _, _)
            | OpCode::Binary(BinaryOpCode::AtomicExchange, _, _)
            | OpCode::BuiltIn(BuiltInOpCode::UaddCarry, _)
            | OpCode::BuiltIn(BuiltInOpCode::UsubBorrow, _)
            | OpCode::BuiltIn(BuiltInOpCode::UmulExtended, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImulExtended, _)
            | OpCode::BuiltIn(BuiltInOpCode::AtomicCompSwap, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageLoad, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicAdd, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicMin, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicMax, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicAnd, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicOr, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicXor, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicExchange, _)
            | OpCode::BuiltIn(BuiltInOpCode::ImageAtomicCompSwap, _)
            // Void instructions:
            | OpCode::Store(..)
            | OpCode::BuiltIn(BuiltInOpCode::ImageStore, _)
            | OpCode::BuiltIn(BuiltInOpCode::PixelLocalStoreANGLE, _)
            | OpCode::BuiltIn(BuiltInOpCode::MemoryBarrier, _)
            | OpCode::BuiltIn(BuiltInOpCode::MemoryBarrierAtomicCounter, _)
            | OpCode::BuiltIn(BuiltInOpCode::MemoryBarrierBuffer, _)
            | OpCode::BuiltIn(BuiltInOpCode::MemoryBarrierImage, _)
            | OpCode::BuiltIn(BuiltInOpCode::Barrier, _)
            | OpCode::BuiltIn(BuiltInOpCode::MemoryBarrierShared, _)
            | OpCode::BuiltIn(BuiltInOpCode::GroupMemoryBarrier, _)
            | OpCode::BuiltIn(BuiltInOpCode::EmitVertex, _)
            | OpCode::BuiltIn(BuiltInOpCode::EndPrimitive, _)
            | OpCode::BuiltIn(BuiltInOpCode::BeginInvocationInterlockNV, _)
            | OpCode::BuiltIn(BuiltInOpCode::EndInvocationInterlockNV, _)
            | OpCode::BuiltIn(BuiltInOpCode::BeginFragmentShaderOrderingINTEL, _)
            | OpCode::BuiltIn(BuiltInOpCode::BeginInvocationInterlockARB, _)
            | OpCode::BuiltIn(BuiltInOpCode::EndInvocationInterlockARB, _)
            | OpCode::BuiltIn(BuiltInOpCode::LoopForwardProgress, _)
        )
    }
}

#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct TypedConstantId {
    pub id: ConstantId,
    pub type_id: TypeId,
    // Note that while constants don't have a precision, there may be one assigned to them in the
    // intermediate ops due to load from `const` variables.
    pub precision: Precision,
}

impl TypedConstantId {
    pub fn new(id: ConstantId, type_id: TypeId, precision: Precision) -> TypedConstantId {
        TypedConstantId { id, type_id, precision }
    }
}

#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct TypedRegisterId {
    pub id: RegisterId,
    pub type_id: TypeId,
    pub precision: Precision,
}

impl TypedRegisterId {
    pub fn new(id: RegisterId, type_id: TypeId, precision: Precision) -> TypedRegisterId {
        TypedRegisterId { id, type_id, precision }
    }
}

// Representation of an IR instruction.  For example:
//
//     %result = Operation %operand1 ...
//
// Most instructions have a result, but some don't (notably Store, void function calls and
// control-flow instructions).  The instructions that don't have a result are directly stored in
// the blocks, but for convenience during visits and transformations, the instructions that have a
// result are indirectly referenced by the blocks, referenced by their result ID.
//
// The `Instruction` type associates a result ID with the instruction (that is otherwise just the
// `OpCode`).
//
// Associated with each result ID is a set of information, such as its type and precision.
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Instruction {
    // The instruction opcode itself.
    pub op: OpCode,
    // The `result` of the operation.  This is always a temporary (register) value.
    pub result: TypedRegisterId,
}

impl Instruction {
    pub fn new(op: OpCode, result: TypedRegisterId) -> Instruction {
        Instruction { op, result }
    }
}

// The entities in a block of the IR.  They are either directly the opcodes themselves (if they
// don't have a result), or an indirect reference to `IRMeta::instructions` by the ID of the result
// they produce.
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BlockInstruction {
    Void(OpCode),
    Register(RegisterId),
}

impl BlockInstruction {
    pub fn new_void(op: OpCode) -> BlockInstruction {
        BlockInstruction::Void(op)
    }

    pub fn new_control_flow(op: OpCode) -> BlockInstruction {
        BlockInstruction::Void(op)
    }

    pub fn new_typed(id: RegisterId) -> BlockInstruction {
        BlockInstruction::Register(id)
    }

    pub fn is_branch(&self) -> bool {
        match self {
            BlockInstruction::Void(op) => op.is_branch(),
            _ => false,
        }
    }

    // Convenience function to get the OpCode of the instruction no matter if Void or Register.
    // The result (if available) is simultaneously returned.
    pub fn get_op_and_result<'block, 'ir: 'block>(
        &'block self,
        ir: &'ir IRMeta,
    ) -> (&'block OpCode, Option<TypedRegisterId>) {
        match self {
            BlockInstruction::Void(op) => (op, None),
            &BlockInstruction::Register(id) => {
                let instruction = ir.get_instruction(id);
                (&instruction.op, Some(instruction.result))
            }
        }
    }
}

// Representation of a block of instructions.  There are no branch instructions inside a block, and
// every block ends with a branch instruction (if, for, return, etc).
//
// Every block may have an input
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Block {
    // Some compilers do a bad job of register allocation, so the ANGLE IR supports scoping
    // variables to blocks.  This information is solely used during code generation for the purpose
    // of declaring variables in the right scope.
    pub variables: Vec<VariableId>,

    // The merge blocks may have an input, which is a more modern way of keeping the IR in SSA
    // form compared with Phi instructions (and is easier to generate text with).  ANGLE's IR uses
    // variables (like SPIR-V) and only ever really uses one parameter with merge inputs, so it's
    // not truly in SSA form.  This could be avoided with temp variables, but having this support
    // makes it easier to translate ?: or short-circuiting && or ||.  ANGLE never produces blocks
    // with more than one input.  If SSA form is needed, it's sufficient to turn this into a vector
    // so all temporary variables can be eliminated.
    pub input: Option<TypedRegisterId>,

    // The instructions inside the block, the last one is always a branch instruction.
    pub instructions: Vec<BlockInstruction>,

    // The IR has the following branch instructions:
    //
    // - Discard: Terminates the current invocation of the fragment shader.
    // - Return: Returns execution to the caller of this function, or terminates the shader if in
    //   `main()`.
    // - Break: Break out of a loop or a switch case.
    //   * Branch is done to the `merge_block` of the innermost loop or switch block.
    // - Continue: Continue to the beginning of the loop.
    //   * If the loop has a continue block, branch is done to `block2` of the innermost loop
    //     block.
    //   * If this is the continue block itself, or if there is no continue block in a loop, branch
    //     is done to the parent of the innermost loop block.  That will always be the block that
    //     evaluates the loop condition.
    //   * If this is part of a do-loop, branch is done to the innermost do block.
    // - Passthrough: Pass through from one switch case to another.
    //   * If this is `case_blocks[i]` in the innermost switch block, branch to `case_blocks[i+1]`
    //     of that block.
    // - NextBlock: Continue to the next block of execution.  This is useful to represent blocks
    //   that are split for various reasons; for example the condition block of a for loop that is
    //   separated from the instructions before it.
    //   * Branch is done to the `merge_block` of this block.
    // - Merge: Branch to the merge block of the innermost control flow structure (if, loop, etc).
    // - If: Based on condition:
    //   * Branch to `block1` if the condition is true.
    //   * Branch to `block2` if the condition is false.
    // - Loop:
    //   * Branch to `loop_condition` first, which terminates in a `LoopIf`.
    //   * Branch to `block1` if the condition is true.
    //   * Branch to `merge_block` if the condition is false.
    //   * If there is a continue block, it is found in `block2`.
    // - DoLoop: Identical to `Loop`, except branches to `block1` instead of `loop_condition`.
    // - Switch: Given case values in `case_blocks`, where `None` denotes the `default` case, based
    //   on given expression:
    //   * Branch to `merge_block` if no matching cases and no default case exists.
    //   * Branch to `case_blocks[i]` if no matching cases and case expression `i` is `None`.
    //   * Branch to `case_blocks[i]` if case expression `i` is equal to the switch expression.
    pub merge_block: Option<Box<Block>>,
    // `loop_condition` is the block that evaluates the loop condition.
    pub loop_condition: Option<Box<Block>>,
    // `block1` is used for true block of `if` and body of loops.
    pub block1: Option<Box<Block>>,
    // `block2` is used for false block of `if` and continue block of `for`.
    pub block2: Option<Box<Block>>,
    // `case_blocks` contain the case blocks of `switch`.
    pub case_blocks: Vec<Block>,
}

impl Drop for Block {
    // Drops the merge chain iteratively, so that the stack depth does not grow with the length of
    // the chain.
    fn drop(&mut self) {
        let mut next = self.merge_block.take();
        while let Some(mut block) = next {
            next = block.merge_block.take();
        }
    }
}

impl Block {
    pub fn new() -> Block {
        Block {
            variables: Vec::new(),
            input: None,
            instructions: Vec::with_capacity(8),
            merge_block: None,
            loop_condition: None,
            block1: None,
            block2: None,
            case_blocks: Vec::new(),
        }
    }

    // Helpers used to create a function, one block at a time.  Moves the intermediary block into a
    // child block.
    pub fn set_merge_block(&mut self, block: Block) {
        debug_assert!(self.merge_block.is_none());
        self.merge_block = Some(Box::new(block));
    }

    pub fn set_sub_block1(&mut self, block: Block) {
        debug_assert!(self.block1.is_none());
        self.block1 = Some(Box::new(block));
    }

    pub fn set_sub_block2(&mut self, block: Block) {
        debug_assert!(self.block2.is_none());
        self.block2 = Some(Box::new(block));
    }

    pub fn set_if_true_block(&mut self, block: Block) {
        self.set_sub_block1(block);
    }

    pub fn has_if_true_block(&self) -> bool {
        self.block1.is_some()
    }

    pub fn set_if_false_block(&mut self, block: Block) {
        self.set_sub_block2(block);
    }

    pub fn set_loop_condition_block(&mut self, block: Block) {
        debug_assert!(self.loop_condition.is_none());
        self.loop_condition = Some(Box::new(block));
    }
    pub fn get_loop_condition_block(&self) -> &Block {
        self.loop_condition.as_ref().unwrap()
    }

    pub fn set_loop_body_block(&mut self, block: Block) {
        self.set_sub_block1(block);
    }
    pub fn get_loop_body_block(&self) -> &Block {
        self.block1.as_ref().unwrap()
    }
    pub fn get_loop_body_block_mut(&mut self) -> &mut Block {
        self.block1.as_mut().unwrap()
    }
    pub fn has_loop_body_block(&self) -> bool {
        self.block1.is_some()
    }

    pub fn set_loop_continue_block(&mut self, block: Block) {
        self.set_sub_block2(block);
    }
    pub fn has_loop_continue_block(&self) -> bool {
        self.block2.is_some()
    }
    pub fn get_loop_continue_block(&self) -> &Block {
        self.block2.as_ref().unwrap()
    }

    pub fn set_switch_case_blocks(&mut self, blocks: Vec<Block>) {
        debug_assert!(self.case_blocks.is_empty());
        self.case_blocks = blocks;
    }

    pub fn add_switch_case_block(&mut self, block: Block) {
        self.case_blocks.push(block);
    }

    pub fn set_sub_blocks(
        &mut self,
        loop_condition_block: Option<Block>,
        block1: Option<Block>,
        block2: Option<Block>,
        case_blocks: Vec<Block>,
    ) {
        if let Some(block) = loop_condition_block {
            self.set_loop_condition_block(block);
        }
        if let Some(block) = block1 {
            self.set_sub_block1(block);
        }
        if let Some(block) = block2 {
            self.set_sub_block2(block);
        }
        self.set_switch_case_blocks(case_blocks);
    }

    // Takes a chain of blocks, and sets them as the merge chain of the current block.  If the
    // current block has a merge block of its own, it is set as the merge block of the given
    // chain.  Effectively, this inserts the given block right after this one.
    //
    // It returns the end of the _input_ merge chain after it is chained to the current block,
    // letting the caller continue to the rest of the original merge chain (which can be found in
    // the `merge_block` of the return value).
    pub fn insert_into_merge_chain(&mut self, block: Block) -> &mut Block {
        let original_merge_block = self.merge_block.take();
        self.set_merge_block(block);

        let result = self.get_merge_chain_last_block_mut();
        result.merge_block = original_merge_block;
        result
    }

    pub fn add_variable_declaration(&mut self, variable_id: VariableId) {
        self.variables.push(variable_id);
    }

    pub fn add_void_instruction(&mut self, op: OpCode) {
        debug_assert!(!self.is_terminated());
        self.instructions.push(BlockInstruction::new_void(op));
    }
    pub fn add_register_instruction(&mut self, id: RegisterId) {
        debug_assert!(!self.is_terminated());
        self.instructions.push(BlockInstruction::new_typed(id));
    }
    pub fn add_typed_instruction(&mut self, inst: instruction::Result) -> TypedId {
        // Helper to add typed instruction created with the `instruction` helpers.  Returns the id
        // of the result, for use in future instructions.
        match inst {
            instruction::Result::Register(id) => {
                self.instructions.push(BlockInstruction::new_typed(id.id));
                TypedId::from_register_id(id)
            }
            instruction::Result::Constant(id) => TypedId::from_typed_constant_id(id),
            instruction::Result::NoOp(id) => id,
            instruction::Result::Void(_) => panic!("Internal error: Expected typed instruction"),
        }
    }
    pub fn add_instruction(&mut self, inst: instruction::Result) {
        // Helper to add instruction created with the `instruction` helpers.
        match inst {
            instruction::Result::Void(op) => self.instructions.push(BlockInstruction::new_void(op)),
            _ => {
                self.add_typed_instruction(inst);
            }
        }
    }
    pub fn prepend_instruction(&mut self, inst: instruction::Result) {
        // Special case of prepending an instruction to the list of instructions.  Used in rare
        // occasions, in particular to replace the merge block input with a variable load
        // instruction for AST-ification.
        self.add_instruction(inst);
        self.instructions.rotate_right(1);
    }

    pub fn prepend_code(&mut self, mut block: Block) {
        // Prepend the code in `block` to the code in `self`.  There may be other blocks that
        // reference `self`, so this operation simply makes `self` the merge block of `block`, then
        // swaps the contents of `self` and `block` to make existing references effectively point
        // to the new code being prepended.
        std::mem::swap(self, &mut block);
        // If there's a merge input, it should remain in place.
        std::mem::swap(&mut self.input, &mut block.input);

        let last_block = self.get_merge_chain_last_block_mut();
        if last_block.is_terminated() {
            // This is possible during IR generation.
            debug_assert!(matches!(last_block.get_terminating_op(), OpCode::NextBlock));
        } else {
            last_block.terminate(OpCode::NextBlock);
        }
        // Note: after the above swap, `block` now contains what was previously in `self`.
        last_block.set_merge_block(block);
    }

    pub fn append_code(&mut self, block: Block) {
        // Append the code in `block` to the code in `self`.  This is done by setting `block` as
        // the merge block of this block (merged with `NextBlock`), and moving the original
        // terminator to `block`.
        //
        // This utility is used during transformations, where every block is already terminated, so
        // the end of the merge chain is usually the end of the GLSL block.
        let self_last_block = self.get_merge_chain_last_block_mut();
        debug_assert!(self_last_block.is_terminated());
        let original_terminator =
            std::mem::replace(self_last_block.get_terminating_op_mut(), OpCode::NextBlock);
        debug_assert!(self_last_block.merge_block.is_none());
        self_last_block.set_merge_block(block);

        let block_last_block = self.get_merge_chain_last_block_mut();
        debug_assert!(!block_last_block.is_terminated());
        block_last_block.terminate(original_terminator);
    }

    // Whether the block is already terminated.  This is used for assertions, but also ensures that
    // dead code after return/break/continue/etc is dropped automatically.
    pub fn is_terminated(&self) -> bool {
        self.instructions
            .last()
            .map(|instruction| match instruction {
                BlockInstruction::Void(op) => op.is_branch(),
                _ => false,
            })
            .unwrap_or(false)
    }

    pub fn terminate(&mut self, op: OpCode) {
        debug_assert!(!self.is_terminated());
        self.add_void_instruction(op);
    }
    pub fn unterminate(&mut self) {
        debug_assert!(self.is_terminated());
        self.instructions.pop();
    }

    // Return the branch op found at the end of this block.
    pub fn get_terminating_op(&self) -> &OpCode {
        match self.instructions.last().unwrap() {
            BlockInstruction::Void(op) => op,
            _ => panic!("Internal error: Expected terminated block"),
        }
    }
    pub fn get_terminating_op_mut(&mut self) -> &mut OpCode {
        match self.instructions.last_mut().unwrap() {
            BlockInstruction::Void(op) => op,
            _ => panic!("Internal error: Expected terminated block"),
        }
    }

    pub fn get_merge_chain_last_block(&self) -> &Block {
        let mut last_block = self;
        while let Some(ref merge_block) = last_block.merge_block {
            last_block = merge_block;
        }
        last_block
    }

    pub fn get_merge_chain_last_block_mut(&mut self) -> &mut Block {
        let mut last_block = self;
        while let Some(ref mut merge_block) = last_block.merge_block {
            last_block = merge_block;
        }
        last_block
    }

    // Return the branch op found at the end of the merge chain of this block.  Useful for sub
    // blocks of another block, for example to retrieve the terminating op of the loop condition.
    pub fn get_merge_chain_terminating_op(&self) -> &OpCode {
        self.get_merge_chain_last_block().get_terminating_op()
    }

    pub fn merge_chain(&self) -> impl Iterator<Item = &Block> {
        std::iter::successors(Some(self), |block| block.merge_block.as_deref())
    }

    // Run a closure on the sub blocks, excluding the merge block.
    pub fn for_each_sub_block<State, Visit>(&self, state: &mut State, visit: &Visit)
    where
        Visit: Fn(&mut State, &Self),
    {
        self.loop_condition.as_ref().inspect(|sub_block| visit(state, sub_block));
        self.block1.as_ref().inspect(|sub_block| visit(state, sub_block));
        self.block2.as_ref().inspect(|sub_block| visit(state, sub_block));
        self.case_blocks.iter().for_each(|sub_block| visit(state, sub_block));
    }
    pub fn for_each_sub_block_mut<State, Transform>(
        &mut self,
        state: &mut State,
        transform: &Transform,
    ) where
        Transform: Fn(&mut State, &mut Self),
    {
        self.loop_condition.as_mut().map(|sub_block| transform(state, sub_block));
        self.block1.as_mut().map(|sub_block| transform(state, sub_block));
        self.block2.as_mut().map(|sub_block| transform(state, sub_block));
        self.case_blocks.iter_mut().for_each(|sub_block| transform(state, sub_block));
    }

    // Appends `block`'s variables and instructions to this block and takes over its branch
    // targets.  `self` must be the unterminated tail of its merge chain.
    pub fn append_block(&mut self, mut block: Block) {
        debug_assert!(block.input.is_none());
        debug_assert!(!self.is_terminated());
        self.variables.extend(std::mem::take(&mut block.variables));
        self.instructions.extend(std::mem::take(&mut block.instructions));
        self.inherit_branch_targets(&mut block);
    }

    pub fn inherit_branch_targets(&mut self, old_block: &mut Block) {
        debug_assert!(self.merge_block.is_none());
        debug_assert!(self.loop_condition.is_none());
        debug_assert!(self.block1.is_none());
        debug_assert!(self.block2.is_none());
        debug_assert!(self.case_blocks.is_empty());

        self.merge_block = old_block.merge_block.take();
        self.loop_condition = old_block.loop_condition.take();
        self.block1 = old_block.block1.take();
        self.block2 = old_block.block2.take();
        self.case_blocks = std::mem::take(&mut old_block.case_blocks);
    }
}

impl instruction::InstructionContainer for &mut Block {
    fn add_register(&mut self, register_id: RegisterId) {
        self.get_merge_chain_last_block_mut().add_register_instruction(register_id);
    }
    fn add_typed_instruction(&mut self, inst: instruction::Result) -> TypedId {
        let last = self.get_merge_chain_last_block_mut();
        debug_assert!(!last.is_terminated());
        last.add_typed_instruction(inst)
    }
    fn add_void_instruction(&mut self, inst: instruction::Result) {
        let last = self.get_merge_chain_last_block_mut();
        debug_assert!(!last.is_terminated());
        last.add_instruction(inst);
    }
    fn declare(&mut self, variable_id: VariableId) {
        self.get_merge_chain_last_block_mut().add_variable_declaration(variable_id);
    }
    fn add_block(&mut self, block: Block) {
        self.get_merge_chain_last_block_mut().append_block(block);
    }
    // If the last transform is BlockInstruction::Register(register), returns `&mut register`.
    fn get_last_instruction_result_register_mut(&mut self) -> Option<&mut RegisterId> {
        self.instructions.last_mut().and_then(|instruction| match instruction {
            BlockInstruction::Register(result) => Some(result),
            _ => None,
        })
    }
}

#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum YuvCscStandard {
    Itu601,
    Itu601FullRange,
    Itu709,
}

// A constant is either a single value (float, int, uint or bool) or is a composite of other
// constant values.  The type of the composite is specified in `Constant::type_id`.
#[derive(Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum ConstantValue {
    Float(f32),
    Int(i32),
    Uint(u32),
    Bool(bool),
    YuvCsc(YuvCscStandard),
    Composite(Vec<ConstantId>),
}

impl ConstantValue {
    pub fn get_float(&self) -> f32 {
        match *self {
            ConstantValue::Float(f) => f,
            _ => panic!("Internal error: Expected a float constant"),
        }
    }

    pub fn get_int(&self) -> i32 {
        match *self {
            ConstantValue::Int(i) => i,
            _ => panic!("Internal error: Expected an int constant"),
        }
    }

    pub fn get_uint(&self) -> u32 {
        match *self {
            ConstantValue::Uint(u) => u,
            _ => panic!("Internal error: Expected an unsigned int constant"),
        }
    }

    pub fn get_bool(&self) -> bool {
        match *self {
            ConstantValue::Bool(b) => b,
            _ => panic!("Internal error: Expected a bool constant"),
        }
    }

    pub fn get_yuv_csc(&self) -> YuvCscStandard {
        match *self {
            ConstantValue::YuvCsc(s) => s,
            _ => panic!("Internal error: Expected a yuvCscStandardEXT constant"),
        }
    }

    pub fn get_index(&self) -> u32 {
        match *self {
            ConstantValue::Int(i) => i as u32,
            ConstantValue::Uint(u) => u,
            _ => panic!("Internal error: Expected an index constant"),
        }
    }

    pub fn is_composite(&self) -> bool {
        matches!(self, ConstantValue::Composite(_))
    }

    pub fn get_composite_elements(&self) -> &Vec<ConstantId> {
        match self {
            ConstantValue::Composite(ids) => ids,
            _ => panic!("Internal error: Attempt to query elements of a non-composite type"),
        }
    }
}

// A constant value.  Constant values are of a given type, and can composite accordingly.
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Constant {
    pub type_id: TypeId,
    pub value: ConstantValue,
    pub is_dead_code_eliminated: bool,
}

impl Constant {
    pub fn new_bool(value: bool) -> Constant {
        Constant {
            type_id: TYPE_ID_BOOL,
            value: ConstantValue::Bool(value),
            is_dead_code_eliminated: false,
        }
    }
    pub fn new_int(value: i32) -> Constant {
        Constant {
            type_id: TYPE_ID_INT,
            value: ConstantValue::Int(value),
            is_dead_code_eliminated: false,
        }
    }
    pub fn new_uint(value: u32) -> Constant {
        Constant {
            type_id: TYPE_ID_UINT,
            value: ConstantValue::Uint(value),
            is_dead_code_eliminated: false,
        }
    }
    pub fn new_float(value: f32) -> Constant {
        Constant {
            type_id: TYPE_ID_FLOAT,
            value: ConstantValue::Float(value),
            is_dead_code_eliminated: false,
        }
    }
    pub fn new_yuv_csc(value: YuvCscStandard) -> Constant {
        Constant {
            type_id: TYPE_ID_YUV_CSC_STANDARD,
            value: ConstantValue::YuvCsc(value),
            is_dead_code_eliminated: false,
        }
    }
    pub fn new_composite(type_id: TypeId, params: Vec<ConstantId>) -> Constant {
        Constant {
            type_id,
            value: ConstantValue::Composite(params),
            is_dead_code_eliminated: false,
        }
    }
}

// Where a name came from.  This affects how it is output.
#[derive(Copy, Clone, PartialEq, Eq, Hash)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum NameSource {
    // A name in the shader itself, which corresponds to an interface variable (input, output,
    // etc).  The backend may rely on this name to be output with a certain prefix.
    ShaderInterface,
    // A name that must be output exactly, because:
    //
    // - It's an ANGLE-internal name, which should not collide with a shader name.
    // - It's `main`.
    Internal,
    // A name that can freely be changed because it's internal to the shader.  The output
    // generator may try its best to retain it as-is, but without guarantees.
    Temporary,
}

// A name associated with a variable, struct, struct field etc.
#[derive(Clone, PartialEq, Eq, Hash)]
pub struct Name {
    // This is a slice into the shader source, a static name, or otherwise an empty string.  Either
    // way (including when it's received as a string from FFI), it lives for the duration of the
    // compilation, and so is considered 'static.
    //
    // This should always be an ASCII string (see `Name::new`). Rust doesn't really care about the
    // contents, and keeping it as bytes lets us avoid UTF-8 validation.
    pub name: &'static IrStr,
    // A suffix used for generated shader interface names, for example extracted samplers.  Having
    // this be separate allows `name` to continue to be a `&'static` string instead of one that's
    // built.  Like `name`, this should always be an ASCII string (see `Name::new`).
    pub suffix: Option<IrString>,
    // Whether the name has any significance other than being debug info.  For example, it may be a
    // name that needs to be output exactly in text because the backend/driver looks for it.
    pub source: NameSource,
}

#[cfg(debug_assertions)]
impl std::fmt::Debug for Name {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "Name({:?}, \"{}\"", self.source, self.name.escape_ascii())?;
        if let Some(suffix) = &self.suffix {
            write!(f, ", suffix \"{}\"", suffix.escape_ascii())?;
        }
        write!(f, ")")
    }
}

impl Name {
    /// Create a new `Name` with the given fields.
    fn new(name: &'static IrStr, suffix: Option<IrString>, source: NameSource) -> Name {
        debug_assert!(name.is_ascii());
        debug_assert!(suffix.iter().all(|suffix| suffix.is_ascii()));
        Name { name, suffix, source }
    }
    // Create a temp name, it is not important if the name is exactly preserved in the output (for
    // example, it's a temporary helper variable etc).  Duplicate names are allowed, and will be
    // made distinguishable if generating text.  Temp names are optional, and might as well be b"".
    pub fn new_temp(name: &'static IrStr) -> Name {
        Self::new(name, None, NameSource::Temporary)
    }
    // A name that must be preserved in some predictable form in the output.  This is useful for
    // backends that reference this name directly, such as with OpenGL.
    pub fn new_interface(name: &'static IrStr) -> Name {
        Self::new(name, None, NameSource::ShaderInterface)
    }
    // A name that must be preserved exactly in the output, for example `main`, or ANGLE internal
    // interface variables.  Avoid prefixes that can be added to user symbols, so that there cannot
    // be collisions between them.
    fn verify_no_user_prefix(name: &'static IrStr) {
        debug_assert!(!name.starts_with(USER_VARIABLE_PREFIX));
        debug_assert!(!name.starts_with(USER_BLOCK_PREFIX));
        debug_assert!(!name.starts_with(TEMP_VARIABLE_PREFIX));
        debug_assert!(!name.starts_with(TEMP_FUNCTION_PREFIX));
        debug_assert!(!name.starts_with(TEMP_STRUCT_PREFIX));
    }
    pub fn new_exact(name: &'static IrStr) -> Name {
        Self::verify_no_user_prefix(name);
        Self::new(name, None, NameSource::Internal)
    }
    pub fn new_exact_struct_field(name: &'static IrStr) -> Name {
        // Same as new_exact(), but without a prefix check.  A struct field can have any name (for
        // example the `far` field of `gl_DepthRangeParameters`)
        Self::new(name, None, NameSource::Internal)
    }
    pub fn new_exact_with_suffix(name: &'static IrStr, suffix: IrString) -> Name {
        Self::verify_no_user_prefix(name);
        Self::new(name, Some(suffix), NameSource::Internal)
    }
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum VariableScope {
    Global,
    Local,
    ForLoopVariable,
    FunctionParam,
}

// Information surrounding a variable.
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Variable {
    pub name: Name,
    pub type_id: TypeId,
    pub precision: Precision,
    pub precise: bool,
    pub decorations: Decorations,
    pub built_in: Option<BuiltIn>,
    pub initializer: Option<ConstantId>,
    pub scope: VariableScope,
    // Reflection info
    pub is_const: bool,
    pub is_static_use: bool,
    pub is_dead_code_eliminated: bool,
}

impl Variable {
    pub fn new(
        name: Name,
        type_id: TypeId,
        precision: Precision,
        precise: bool,
        decorations: Decorations,
        built_in: Option<BuiltIn>,
        initializer: Option<ConstantId>,
        scope: VariableScope,
    ) -> Variable {
        Variable {
            name,
            type_id,
            precision,
            precise,
            decorations,
            built_in,
            initializer,
            scope,
            is_const: false,
            is_static_use: false,
            is_dead_code_eliminated: false,
        }
    }

    // Const variables are only created during parse.  They are replaced by constants and never
    // referenced, and only serve the purpose of holding the assigned precision to the constant.
    // That precision affects the precision of operations they are involved in.
    pub fn new_const(name: Name, type_id: TypeId, precision: Precision, precise: bool) -> Variable {
        Variable {
            name,
            type_id,
            precision,
            precise,
            decorations: Decorations::new_none(),
            built_in: None,
            initializer: None,
            scope: VariableScope::Global,
            is_const: true,
            is_static_use: false,
            is_dead_code_eliminated: false,
        }
    }

    pub fn is_built_in(&self) -> bool {
        self.built_in.is_some()
    }

    pub fn is_interface_variable(&self) -> bool {
        self.scope == VariableScope::Global
            && (self.is_built_in() || !self.decorations.decorations.is_empty())
    }

    // Returns whether the variable is local to a function (`Local`, `ForLoopVariable`, or
    // `FunctionParam`).  Built-in variables are always global, so they are never function-local.
    pub fn is_function_local(&self) -> bool {
        match self.scope {
            VariableScope::Global => false,
            VariableScope::Local
            | VariableScope::ForLoopVariable
            | VariableScope::FunctionParam => true,
        }
    }
}

#[derive(Copy, Clone, Eq, PartialEq, Hash)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BuiltIn {
    // The BuiltIn enum value X corresponds to gl_X in GLSL.
    InstanceID,
    VertexID,
    // InstanceIndex and VertexIndex are used internally to implement InstanceID and VertexID.
    InstanceIndex,
    VertexIndex,
    Position,
    PointSize,
    BaseVertex,
    BaseInstance,
    DrawID,
    FragCoord,
    FrontFacing,
    PointCoord,
    HelperInvocation,
    FragColor,
    FragData,
    FragDepth,
    SecondaryFragColorEXT,
    SecondaryFragDataEXT,
    DepthRange,
    ViewIDOVR,
    ClipDistance,
    CullDistance,
    LastFragColor,
    LastFragData,
    LastFragDepthARM,
    LastFragStencilARM,
    ShadingRateEXT,
    PrimitiveShadingRateEXT,
    SampleID,
    SamplePosition,
    SampleMaskIn,
    SampleMask,
    NumSamples,
    NumWorkGroups,
    WorkGroupID,
    LocalInvocationID,
    GlobalInvocationID,
    LocalInvocationIndex,
    PerVertexIn,
    PerVertexOut,
    PrimitiveIDIn,
    InvocationID,
    PrimitiveID,
    // gl_Layer as GS output (or VS output, used internally to emulate multiview)
    LayerOut,
    // gl_Layer as FS input
    LayerIn,
    PatchVerticesIn,
    TessLevelOuter,
    TessLevelInner,
    TessCoord,
    BoundingBoxOES,
}

// Whether a function parameter is `in`, `out` or `inout`.
#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum FunctionParamDirection {
    Input,
    Output,
    InputOutput,
}

#[derive(Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct FunctionParam {
    pub variable_id: VariableId,
    pub direction: FunctionParamDirection,
}

impl FunctionParam {
    pub fn new(variable_id: VariableId, direction: FunctionParamDirection) -> FunctionParam {
        FunctionParam { variable_id, direction }
    }
}

// A function is defined by its name, parameters, return type and a graph of blocks.  The blocks
// are specified separately in `IR`.
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Function {
    pub name: Name,
    pub params: Vec<FunctionParam>,
    pub return_type_id: TypeId,
    pub return_precision: Precision,
    pub return_precise: bool,
    pub return_decorations: Decorations,
}

impl Function {
    pub fn new(
        name: &'static IrStr,
        params: Vec<FunctionParam>,
        return_type_id: TypeId,
        return_precision: Precision,
        return_precise: bool,
        return_decorations: Decorations,
    ) -> Function {
        Function {
            // Keep the exact name for main() only
            name: if name == b"main" { Name::new_exact(name) } else { Name::new_temp(name) },
            params,
            return_type_id,
            return_precision,
            return_precise,
            return_decorations,
        }
    }
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum ShaderType {
    Vertex,
    TessellationControl,
    TessellationEvaluation,
    Geometry,
    Fragment,
    Compute,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum Precision {
    NotApplicable,
    Unassigned,
    Low,
    Medium,
    High,
}

impl Precision {
    pub fn is_assigned(&self) -> bool {
        *self != Precision::NotApplicable && *self != Precision::Unassigned
    }
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BlockStorage {
    Shared,
    Packed,
    Std140,
    Std430,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum MatrixPacking {
    ColumnMajor,
    RowMajor,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum Depth {
    Any,
    Greater,
    Less,
    Unchanged,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum ImageInternalFormat {
    RGBA32F,
    RGBA16F,
    R32F,
    RGBA32UI,
    RGBA16UI,
    RGBA8UI,
    R32UI,
    RGBA32I,
    RGBA16I,
    RGBA8I,
    R32I,
    RGBA8,
    RGBA8SNORM,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum GeometryPrimitive {
    Undefined,
    Points,
    Lines,
    LinesAdjacency,
    Triangles,
    TrianglesAdjacency,
    LineStrip,
    TriangleStrip,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum TessellationPrimitive {
    Undefined,
    Triangles,
    Quads,
    Isolines,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum TessellationSpacing {
    Undefined,
    EqualSpacing,
    FractionalEvenSpacing,
    FractionalOddSpacing,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum TessellationOrdering {
    Undefined,
    Cw,
    Ccw,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum EmulatedMultiDraw {
    DrawID,
    BaseVertex,
    BaseInstance,
}

#[derive(Copy, Clone, PartialEq)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum Decoration {
    // Corresponding to GLSL qualifiers with the same name
    Invariant,
    Smooth,
    Flat,
    NoPerspective,
    Centroid,
    Sample,
    Patch,
    Shared,
    ReadOnly,
    WriteOnly,
    Coherent,
    Restrict,
    Volatile,
    Uniform,
    Buffer,
    PushConstant,
    NonCoherent,
    Yuv,
    // Indicates that a variable (excluding built-ins) is an input to the shader
    Input,
    // Indicates that a variable (excluding built-ins) is an output of the shader
    Output,
    // Indicates that a variable (excluding built-ins) is both an input to and output of the
    // shader, used in EXT_shader_framebuffer_fetch.
    InputOutput,
    // The location qualifier of an input or output
    Location(u32),
    // The index qualifier per EXT_blend_func_extended
    Index(u32),
    // The input attachment qualifier for EXT_shader_framebuffer_fetch support
    InputAttachmentIndex(u32),
    // Specialization constant index
    SpecConst(u32),
    // The storage of UBO and SSBO blocks.
    Block(BlockStorage),
    // The binding qualifier
    Binding(u32),
    // The offset qualifier
    Offset(u32),
    // The matrix packing of a block or struct field
    MatrixPacking(MatrixPacking),
    // The depth qualifier
    Depth(Depth),
    // Internal format declared on storage images
    ImageInternalFormat(ImageInternalFormat),
    // Used internally to implement OES_shader_multisample_interpolation for Metal.
    Interpolant,
    // Used internally to implement ANGLE_pixel_local_storage, indicates a D3D 11.3 Rasterizer
    // Order Views (ROV) and Metal raster_order_groups.
    RasterOrdered,
    // Used internally to emulate instanced multiview.
    EmulatedViewIDOut,
    EmulatedViewIDIn,
    // Used internally to emulate multidraw built-ins.
    EmulatedMultiDrawBuiltIn(EmulatedMultiDraw),
}

// A set of decorations that only affect variables.  They are placed in a vector that's expected to
// always be very short.
#[derive(Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Decorations {
    pub decorations: Vec<Decoration>,
}

impl Decorations {
    pub fn new_none() -> Decorations {
        Decorations { decorations: Vec::new() }
    }
    pub fn new(decorations: Vec<Decoration>) -> Decorations {
        Decorations { decorations }
    }
    pub fn add_invariant(&mut self) {
        if !self.has(Decoration::Invariant) {
            self.decorations.push(Decoration::Invariant);
        }
    }
    pub fn has(&self, query: Decoration) -> bool {
        self.decorations.contains(&query)
    }
}

// For decorations with data, macros are needed to simplify querying and extracting them.
//
// has_decoration: Similar to Decorations::has, but for enums with data.  For example:
//
//     has_decoration!(decorations, Decoration::Location) // returns a bool
//
// get_decoration: Get a decoration matching a variant.  For example:
//
//     get_decoration!(decorations, Decoration::Location) // returns Some(Location(l)) or None
//
// get_decoration_value: Get the value inside a decoration matching a variant.  For example:
//
//     get_decoration_value!(decorations, Decoration::Location) // returns Some(l) or None
macro_rules! has_decoration {
    ($decorations:expr, $variant:path) => {
        $decorations.decorations.iter().any(|decoration| matches!(decoration, $variant(..)))
    };
}
macro_rules! get_decoration {
    ($decorations:expr, $variant:path) => {
        $decorations
            .decorations
            .iter()
            .find(|decoration| matches!(decoration, $variant(..)))
            .copied()
    };
}
macro_rules! get_decoration_value {
    ($decorations:expr, $variant:path) => {
        $decorations.decorations.iter().find_map(|decoration| {
            if let $variant(value) = decoration { Some(*value) } else { None }
        })
    };
}
pub(crate) use get_decoration;
pub(crate) use get_decoration_value;
pub(crate) use has_decoration;

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum BasicType {
    Void,
    Float,
    Int,
    Uint,
    Bool,
    AtomicCounter,
    // To support EXT_YUV_target
    YuvCscStandard,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum ImageBasicType {
    Float,
    Int,
    Uint,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum ImageDimension {
    // Note: D2 is 2D, but works around identifier starting with number
    D2,
    D3,
    Cube,
    Rect,
    Buffer,
    // For OES_EGL_image_external
    External,
    // For GL_EXT_YUV_target
    ExternalY2Y,
    // For ANGLE_shader_pixel_local_storage
    PixelLocal,
    // For subpass inputs
    Subpass,
}

#[derive(Eq, PartialEq, Hash, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct ImageType {
    pub dimension: ImageDimension,
    pub is_sampled: bool,
    pub is_array: bool,
    pub is_ms: bool,
    pub is_shadow: bool,
}

// A field of a struct or interface block.
#[derive(Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub struct Field {
    pub name: Name,
    pub type_id: TypeId,
    pub precision: Precision,
    pub precise: bool,
    pub decorations: Decorations,
    pub built_in: Option<BuiltIn>,
    // Reflection info.  Tracking is only needed for fields of nameless interface blocks.
    pub is_static_use: bool,
}

impl Field {
    pub fn new(
        name: Name,
        type_id: TypeId,
        precision: Precision,
        precise: bool,
        decorations: Decorations,
        built_in: Option<BuiltIn>,
    ) -> Field {
        Field { name, type_id, precision, precise, decorations, built_in, is_static_use: false }
    }
}

#[derive(PartialEq, Copy, Clone)]
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum StructSpecialization {
    Struct,
    InterfaceBlock,
}

// The type of an expression.  Types can be recursive, for example a vector, matrix or array of
// another type.
#[cfg_attr(debug_assertions, derive(Debug))]
pub enum Type {
    // Representing Void, Float, Int, Uint, Bool, YuvCscStandard and AtomicCounter
    Scalar(BasicType),
    // Representing FloatImage, IntImage and UintImage
    Image(ImageBasicType, ImageType),
    // Representing Struct, may represent an interface block as well.
    Struct(Name, Vec<Field>, StructSpecialization),
    // A vector of other Scalar types
    Vector(TypeId, u32),
    // A matrix of other Vector types (which are columns)
    Matrix(TypeId, u32),
    // An array of other types
    Array(TypeId, u32),
    UnsizedArray(TypeId),
    // A pointer to a type, includes variables, access chains etc
    Pointer(TypeId),
    // An eliminated type that doesn't need to be declared in the output.
    DeadCodeEliminated,
}

impl PartialEq for Type {
    fn eq(&self, other: &Self) -> bool {
        match (self, other) {
            (Type::Scalar(basic_type_1), Type::Scalar(basic_type_2)) => {
                basic_type_1 == basic_type_2
            }
            (
                Type::Image(basic_image_type_1, image_type_1),
                Type::Image(basic_image_type_2, image_type_2),
            ) => basic_image_type_1 == basic_image_type_2 && image_type_1 == image_type_2,
            // https://registry.khronos.org/OpenGL/specs/es/3.2/GLSL_ES_Specification_3.20.html#structures
            // Two structure types are the same if they have the same name
            // However, the GLSL parser code will assign an empty string for the struct name if it
            // is declared in the following way: struct
            // {
            //     int field;
            // }s;
            // This means if the GLSL shader code declares 2 struct types:
            // struct
            // {
            //     int field;
            // }s1;
            //
            // struct
            // {
            //     int field;
            // }s2;
            // In IR, both will ends up with the same Struct Name.
            // In this case, we should treat them as different types even if the struct Name are
            // equal.
            (Type::Struct(name1, _, _), Type::Struct(name2, _, _)) => name1 == name2,
            (
                Type::Vector(scalar_type_id_1, vector_size_1),
                Type::Vector(scalar_type_id_2, vector_size_2),
            ) => scalar_type_id_1 == scalar_type_id_2 && vector_size_1 == vector_size_2,
            (
                Type::Matrix(vector_type_id_1, matrix_size_1),
                Type::Matrix(vector_type_id_2, matrix_size_2),
            ) => vector_type_id_1 == vector_type_id_2 && matrix_size_1 == matrix_size_2,
            (
                Type::Array(element_type_id_1, array_size_1),
                Type::Array(element_type_id_2, array_size_2),
            ) => element_type_id_1 == element_type_id_2 && array_size_1 == array_size_2,
            (Type::UnsizedArray(element_type_id_1), Type::UnsizedArray(element_type_id_2)) => {
                element_type_id_1 == element_type_id_2
            }
            (Type::Pointer(pointed_type_id_1), Type::Pointer(pointed_type_id_2)) => {
                pointed_type_id_1 == pointed_type_id_2
            }
            (Type::DeadCodeEliminated, Type::DeadCodeEliminated) => true,
            _ => false,
        }
    }
}

impl Eq for Type {}

impl Hash for Type {
    fn hash<H: Hasher>(&self, state: &mut H) {
        core::mem::discriminant(self).hash(state);
        match self {
            Type::Scalar(basic_type) => basic_type.hash(state),
            Type::Image(image_basic_type, image_type) => {
                image_basic_type.hash(state);
                image_type.hash(state);
            }
            // https://registry.khronos.org/OpenGL/specs/es/3.2/GLSL_ES_Specification_3.20.html#structures
            // Two structure types are the same if they have the same name
            Type::Struct(name, _, _) => name.hash(state),
            Type::Vector(scalar_type_id, vector_size) => {
                scalar_type_id.hash(state);
                vector_size.hash(state);
            }
            Type::Matrix(vector_type_id, matrix_size) => {
                vector_type_id.hash(state);
                matrix_size.hash(state);
            }
            Type::Array(element_type_id, array_size) => {
                element_type_id.hash(state);
                array_size.hash(state);
            }
            Type::UnsizedArray(element_type_id) => element_type_id.hash(state),
            Type::Pointer(pointed_type_id) => pointed_type_id.hash(state),
            Type::DeadCodeEliminated => {}
        }
    }
}

impl Type {
    pub fn new_void() -> Type {
        Type::Scalar(BasicType::Void)
    }
    pub fn new_scalar(basic_type: BasicType) -> Type {
        Type::Scalar(basic_type)
    }
    pub fn new_image(basic_type: ImageBasicType, image_type: ImageType) -> Type {
        Type::Image(basic_type, image_type)
    }
    pub fn new_struct(
        name: Name,
        fields: Vec<Field>,
        specialization: StructSpecialization,
    ) -> Type {
        Type::Struct(name, fields, specialization)
    }
    pub fn new_vector(type_id: TypeId, count: u32) -> Type {
        Type::Vector(type_id, count)
    }
    pub fn new_matrix(type_id: TypeId, count: u32) -> Type {
        Type::Matrix(type_id, count)
    }
    pub fn new_array(type_id: TypeId, count: u32) -> Type {
        Type::Array(type_id, count)
    }
    pub fn new_unsized_array(type_id: TypeId) -> Type {
        Type::UnsizedArray(type_id)
    }
    pub fn new_pointer(type_id: TypeId) -> Type {
        Type::Pointer(type_id)
    }

    pub fn is_scalar(&self) -> bool {
        matches!(self, Type::Scalar(_))
    }
    pub fn is_scalar_atomic_counter(&self) -> bool {
        matches!(self, Type::Scalar(BasicType::AtomicCounter))
    }

    pub fn is_vector(&self) -> bool {
        matches!(self, Type::Vector(..))
    }

    pub fn is_matrix(&self) -> bool {
        matches!(self, Type::Matrix(..))
    }

    pub fn is_image(&self) -> bool {
        matches!(self, Type::Image(..))
    }
    pub fn is_sampled_image(&self) -> bool {
        matches!(self, Type::Image(_, ImageType { is_sampled: true, .. }))
    }
    pub fn is_pixel_local_storage_plane(&self) -> bool {
        matches!(self, Type::Image(_, ImageType { dimension: ImageDimension::PixelLocal, .. }))
    }
    pub fn is_opaque(&self) -> bool {
        matches!(self, Type::Image(..) | Type::Scalar(BasicType::AtomicCounter))
    }

    pub fn is_array(&self) -> bool {
        matches!(self, Type::Array(..))
    }
    pub fn is_array_of_array(&self, ir_meta: &IRMeta) -> bool {
        match *self {
            Type::Array(element_id, _) => ir_meta.get_type(element_id).is_array(),
            _ => false,
        }
    }

    pub fn is_unsized_array(&self) -> bool {
        matches!(self, Type::UnsizedArray(_))
    }

    pub fn is_struct(&self) -> bool {
        matches!(self, Type::Struct(..))
    }

    pub fn is_struct_with_empty_name(&self) -> bool {
        match self {
            Type::Struct(struct_name, _, _) => struct_name.name.is_empty(),
            _ => false,
        }
    }

    pub fn is_struct_interface_block(&self) -> bool {
        matches!(self, Type::Struct(_, _, StructSpecialization::InterfaceBlock))
    }

    fn is_struct_containing_samplers_helper(&self, ir_meta: &IRMeta) -> bool {
        // The parser puts samplers at the end of the struct, so check the fields from the back for
        // any sampler or struct that contains samplers.  Samplers in struct are only valid in ESSL
        // 100, so this function is unnecessary to call for higher versions.
        self.is_sampled_image()
            || match self {
                Type::Struct(_, fields, StructSpecialization::Struct) => {
                    fields.iter().rev().any(|field| {
                        let type_info = ir_meta.get_type(field.type_id);
                        type_info.is_struct_containing_samplers_helper(ir_meta)
                    })
                }
                &Type::Array(element_type_id, _) => {
                    let type_info = ir_meta.get_type(element_type_id);
                    type_info.is_struct_containing_samplers_helper(ir_meta)
                }
                _ => false,
            }
    }
    pub fn is_struct_containing_samplers(&self, ir_meta: &IRMeta) -> bool {
        self.is_struct() && self.is_struct_containing_samplers_helper(ir_meta)
    }
    pub fn is_struct_containing_only_samplers(&self, ir_meta: &IRMeta) -> bool {
        if let Type::Struct(_, fields, StructSpecialization::Struct) = self {
            // The parser puts samplers and struct-with-only-samplers at the end of the struct, so
            // if the first element is either of those, then the whole struct has only samplers.
            fields
                .first()
                .map(|field| {
                    let type_id = ir_meta.get_base_element_type(field.type_id);
                    let type_info = ir_meta.get_type(type_id);
                    type_info.is_sampled_image()
                        || type_info.is_struct_containing_only_samplers(ir_meta)
                })
                .unwrap_or(true)
        } else {
            false
        }
    }

    pub fn is_matrix_packing_applicable(&self, ir_meta: &IRMeta) -> bool {
        // Matrix can be nested within structs or arrays.
        match self {
            &Type::Array(element_type_id, _) | &Type::UnsizedArray(element_type_id) => {
                ir_meta.get_type(element_type_id).is_matrix_packing_applicable(ir_meta)
            }
            &Type::Struct(_, ref fields, StructSpecialization::Struct) => fields
                .iter()
                .any(|field| ir_meta.get_type(field.type_id).is_matrix_packing_applicable(ir_meta)),
            &Type::Matrix(..) => true,
            _ => false,
        }
    }

    pub fn is_pointer(&self) -> bool {
        matches!(self, Type::Pointer(_))
    }

    pub fn is_dead_code_eliminated(&self) -> bool {
        matches!(self, Type::DeadCodeEliminated)
    }

    pub fn get_scalar_basic_type(&self) -> BasicType {
        match self {
            &Type::Scalar(basic_type) => basic_type,
            _ => panic!("Internal error: Expected scalar type"),
        }
    }

    pub fn get_vector_size(&self) -> Option<u32> {
        match self {
            &Type::Vector(_, count) => Some(count),
            _ => None,
        }
    }

    pub fn get_matrix_size(&self) -> Option<u32> {
        match self {
            &Type::Matrix(_, count) => Some(count),
            _ => None,
        }
    }

    pub fn get_element_type_id(&self) -> Option<TypeId> {
        match *self {
            Type::Vector(element_id, _) => Some(element_id),
            Type::Matrix(element_id, _) => Some(element_id),
            Type::Array(element_id, _) => Some(element_id),
            Type::UnsizedArray(element_id) => Some(element_id),
            Type::Pointer(element_id) => Some(element_id),
            _ => None,
        }
    }

    pub fn get_struct_field(&self, field: u32) -> &Field {
        match self {
            Type::Struct(_, fields, _) => &fields[field as usize],
            _ => panic!("Internal error: Expected struct type"),
        }
    }

    pub fn get_image_type(&self) -> (ImageBasicType, &ImageType) {
        match self {
            Type::Image(basic_type, image_type) => (*basic_type, image_type),
            _ => panic!("Internal error: Expected image type"),
        }
    }

    pub fn get_total_component_count(&self, ir_meta: &IRMeta) -> u32 {
        let mut total_components = 1;

        if let &Type::Matrix(vector_type_id, count) = self {
            let vector_type_info = ir_meta.get_type(vector_type_id);
            total_components = count * vector_type_info.get_vector_size().unwrap();
        } else if let &Type::Vector(_, count) = self {
            total_components = count;
        }

        total_components
    }
}

#[cfg_attr(debug_assertions, derive(Debug))]
pub struct AdvancedBlendEquations {
    pub multiply: bool,
    pub screen: bool,
    pub overlay: bool,
    pub darken: bool,
    pub lighten: bool,
    pub colordodge: bool,
    pub colorburn: bool,
    pub hardlight: bool,
    pub softlight: bool,
    pub difference: bool,
    pub exclusion: bool,
    pub hsl_hue: bool,
    pub hsl_saturation: bool,
    pub hsl_color: bool,
    pub hsl_luminosity: bool,
}

impl AdvancedBlendEquations {
    pub fn new() -> AdvancedBlendEquations {
        AdvancedBlendEquations {
            multiply: false,
            screen: false,
            overlay: false,
            darken: false,
            lighten: false,
            colordodge: false,
            colorburn: false,
            hardlight: false,
            softlight: false,
            difference: false,
            exclusion: false,
            hsl_hue: false,
            hsl_saturation: false,
            hsl_color: false,
            hsl_luminosity: false,
        }
    }

    pub fn set_all(&mut self) {
        self.multiply = true;
        self.screen = true;
        self.overlay = true;
        self.darken = true;
        self.lighten = true;
        self.colordodge = true;
        self.colorburn = true;
        self.hardlight = true;
        self.softlight = true;
        self.difference = true;
        self.exclusion = true;
        self.hsl_hue = true;
        self.hsl_saturation = true;
        self.hsl_color = true;
        self.hsl_luminosity = true;
    }

    pub fn add(&mut self, equations: Self) {
        self.multiply |= equations.multiply;
        self.screen |= equations.screen;
        self.overlay |= equations.overlay;
        self.darken |= equations.darken;
        self.lighten |= equations.lighten;
        self.colordodge |= equations.colordodge;
        self.colorburn |= equations.colorburn;
        self.hardlight |= equations.hardlight;
        self.softlight |= equations.softlight;
        self.difference |= equations.difference;
        self.exclusion |= equations.exclusion;
        self.hsl_hue |= equations.hsl_hue;
        self.hsl_saturation |= equations.hsl_saturation;
        self.hsl_color |= equations.hsl_color;
        self.hsl_luminosity |= equations.hsl_luminosity;
    }

    pub fn all(&self) -> bool {
        self.multiply
            && self.screen
            && self.overlay
            && self.darken
            && self.lighten
            && self.colordodge
            && self.colorburn
            && self.hardlight
            && self.softlight
            && self.difference
            && self.exclusion
            && self.hsl_hue
            && self.hsl_saturation
            && self.hsl_color
            && self.hsl_luminosity
    }
}

#[cfg_attr(debug_assertions, derive(Debug))]
pub struct FieldsUsedWithTexelFetch {
    // If subfields is empty, this variable/field is itself a sampler that is statically used with
    // `texelFetch`.  Otherwise, the subfields are used with `texelFetch`.
    pub subfields: HashMap<u32, FieldsUsedWithTexelFetch>,
}

impl FieldsUsedWithTexelFetch {
    fn new() -> FieldsUsedWithTexelFetch {
        FieldsUsedWithTexelFetch { subfields: HashMap::new() }
    }
}

// Options controlling which post-transform invariants the validator enforces.  Lives here rather
// than in `validator.rs` because `validator.rs` is not always built.
pub struct ValidatorOptions {
    // Whether every `out`/`inout` operand of `OpCode::Call` must satisfy
    // `util::is_whole_unaliased_local_out_arg`.  Set by `transform::stage_call_out_arguments`.
    pub call_out_args_are_unaliased_locals: bool,
}

impl ValidatorOptions {
    fn new() -> ValidatorOptions {
        ValidatorOptions { call_out_args_are_unaliased_locals: false }
    }
}

// The entire IR.  At a high level, the IR is:
//
// - A set of types
// - A set of constants
// - A set of variables
// - A set of Functions
//
// Each of the above is implemented as a map of the respective ID to data.  Additionally, the IR
// carries other global data, such as shader type, enabled advanced blend equations, geometry or
// tessellation parameters etc.
//
// Transformations traverse functions and mutate them.  The rest of the IR may be accessed and
// modified during these transformations too.  Since the many layers of helper functions and
// closures makes it hard for Rust to verify things, everything in the IR except the function
// blocks are split into an `IRMeta` struct (allowing both the `.functions` and `.meta` to be
// borrowed as &mut).
pub struct IRMeta {
    types: Vec<Type>,
    constants: Vec<Constant>,
    variables: Vec<Variable>,
    functions: Vec<Function>,

    // List of instructions indexed by register ID.  Stored in a global array, this allows
    // easy look up of instructions that calculate an id, such as the parameter of another
    // instruction.
    instructions: Vec<Instruction>,

    // List of global variables.
    global_variables: Vec<VariableId>,

    // Id of main().
    main_function_id: Option<FunctionId>,

    // Maps to look up the id of existing types.  This ensures that the type ids are unique and
    // there are no duplicate types.
    image_type_map: HashMap<(ImageBasicType, ImageType), TypeId>,
    array_type_map: HashMap<(TypeId, u32), TypeId>,
    pointer_type_map: HashMap<TypeId, TypeId>,

    // Maps to look up the id of existing constants to avoid duplicates even though they are
    // harmless.  Note that float constants are hashed by their bit pattern as integers because
    // Rust does not implement Eq and Hash for f32.
    float_constant_map: HashMap<u32, ConstantId>,
    int_constant_map: HashMap<i32, ConstantId>,
    uint_constant_map: HashMap<u32, ConstantId>,
    composite_constant_map: HashMap<(TypeId, Vec<ConstantId>), ConstantId>,

    // Data that globally affects the shader:
    shader_type: ShaderType,

    // Affecting vertex shaders:
    num_views: u32,

    // Affecting fragment shaders:
    early_fragment_tests: bool,
    advanced_blend_equations: AdvancedBlendEquations,

    // Affecting tessellation control shaders:
    tcs_vertices: u32,

    // Affecting tessellation evaluation shaders:
    tes_primitive: TessellationPrimitive,
    tes_vertex_spacing: TessellationSpacing,
    tes_ordering: TessellationOrdering,
    tes_point_mode: bool,

    // Affecting geometry shaders:
    gs_primitive_in: GeometryPrimitive,
    gs_primitive_out: GeometryPrimitive,
    gs_invocations: u32,
    gs_max_vertices: u32,

    // Affecting compute shaders:
    compute_local_size: [u32; 3],

    // Affecting pre-fragment shaders, whether gl_PerVertex is redeclared by the shader or not
    // matters; with GLSL output, we cannot unconditionally declare gl_PerVertex in geometry shader
    // for example without also doing that in the vertex shader, because then there'd be an
    // interface mismatch.
    per_vertex_in_is_redeclared: bool,
    per_vertex_out_is_redeclared: bool,
    // TODO(http://anglebug.com/349994211): invariant and others that can be globally set, do they
    // need to be tracked here?

    // Set of variables that are required to be zero-initialized before output generation.  This
    // set is determined during parse, but zero-initialization needs to be done late in
    // compilation.
    variables_pending_zero_initialization: HashSet<VariableId>,
    // Shader reflection info
    reflection_info: reflection::Info,
    uses_secondary_frag_data: bool,
    samplers_used_with_texel_fetch: HashMap<VariableId, FieldsUsedWithTexelFetch>,
    validator_options: ValidatorOptions,
}

impl IRMeta {
    pub fn new(shader_type: ShaderType) -> IRMeta {
        let mut types = vec![
            // Corresponding to TYPE_ID_VOID
            Type::new_void(),
            // Corresponding to TYPE_ID_FLOAT
            Type::new_scalar(BasicType::Float),
            // Corresponding to TYPE_ID_INT
            Type::new_scalar(BasicType::Int),
            // Corresponding to TYPE_ID_UINT
            Type::new_scalar(BasicType::Uint),
            // Corresponding to TYPE_ID_BOOL
            Type::new_scalar(BasicType::Bool),
            // Corresponding to TYPE_ID_ATOMIC_COUNTER
            Type::new_scalar(BasicType::AtomicCounter),
            // Corresponding to TYPE_ID_YUV_CSC_STANDARD
            Type::new_scalar(BasicType::YuvCscStandard),
            // Corresponding to TYPE_ID_VEC2
            Type::new_vector(TYPE_ID_FLOAT, 2),
            // Corresponding to TYPE_ID_VEC3
            Type::new_vector(TYPE_ID_FLOAT, 3),
            // Corresponding to TYPE_ID_VEC4
            Type::new_vector(TYPE_ID_FLOAT, 4),
            // Corresponding to TYPE_ID_IVEC2
            Type::new_vector(TYPE_ID_INT, 2),
            // Corresponding to TYPE_ID_IVEC3
            Type::new_vector(TYPE_ID_INT, 3),
            // Corresponding to TYPE_ID_IVEC4
            Type::new_vector(TYPE_ID_INT, 4),
            // Corresponding to TYPE_ID_UVEC2
            Type::new_vector(TYPE_ID_UINT, 2),
            // Corresponding to TYPE_ID_UVEC3
            Type::new_vector(TYPE_ID_UINT, 3),
            // Corresponding to TYPE_ID_UVEC4
            Type::new_vector(TYPE_ID_UINT, 4),
            // Corresponding to TYPE_ID_BVEC2
            Type::new_vector(TYPE_ID_BOOL, 2),
            // Corresponding to TYPE_ID_BVEC3
            Type::new_vector(TYPE_ID_BOOL, 3),
            // Corresponding to TYPE_ID_BVEC4
            Type::new_vector(TYPE_ID_BOOL, 4),
            // Corresponding to TYPE_ID_MAT2
            Type::new_matrix(TYPE_ID_VEC2, 2),
            // Corresponding to TYPE_ID_MAT2X3
            Type::new_matrix(TYPE_ID_VEC3, 2),
            // Corresponding to TYPE_ID_MAT2X4
            Type::new_matrix(TYPE_ID_VEC4, 2),
            // Corresponding to TYPE_ID_MAT3X2
            Type::new_matrix(TYPE_ID_VEC2, 3),
            // Corresponding to TYPE_ID_MAT3
            Type::new_matrix(TYPE_ID_VEC3, 3),
            // Corresponding to TYPE_ID_MAT3X4
            Type::new_matrix(TYPE_ID_VEC4, 3),
            // Corresponding to TYPE_ID_MAT4X2
            Type::new_matrix(TYPE_ID_VEC2, 4),
            // Corresponding to TYPE_ID_MAT4X3
            Type::new_matrix(TYPE_ID_VEC3, 4),
            // Corresponding to TYPE_ID_MAT4
            Type::new_matrix(TYPE_ID_VEC4, 4),
        ];

        let mut constants = vec![
            // Corresponding to CONSTANT_ID_FALSE
            Constant::new_bool(false),
            // Corresponding to CONSTANT_ID_TRUE
            Constant::new_bool(true),
            // Corresponding to CONSTANT_ID_FLOAT_ZERO
            Constant::new_float(0.0),
            // Corresponding to CONSTANT_ID_FLOAT_ONE
            Constant::new_float(1.0),
            // Corresponding to CONSTANT_ID_FLOAT_NEGATIVE_ONE
            Constant::new_float(-1.0),
            // Corresponding to CONSTANT_ID_FLOAT_HALF
            Constant::new_float(0.5),
            // Corresponding to CONSTANT_ID_INT_ZERO
            Constant::new_int(0),
            // Corresponding to CONSTANT_ID_INT_ONE
            Constant::new_int(1),
            // Corresponding to CONSTANT_ID_UINT_ZERO
            Constant::new_uint(0),
            // Corresponding to CONSTANT_ID_UINT_ONE
            Constant::new_uint(1),
            // Corresponding to CONSTANT_ID_YUV_CSC_ITU601
            Constant::new_yuv_csc(YuvCscStandard::Itu601),
            // Corresponding to CONSTANT_ID_YUV_CSC_ITU601_FULL_RANGE
            Constant::new_yuv_csc(YuvCscStandard::Itu601FullRange),
            // Corresponding to CONSTANT_ID_YUV_CSC_ITU709
            Constant::new_yuv_csc(YuvCscStandard::Itu709),
        ];

        let mut variables = Vec::new();
        let mut functions = Vec::new();
        let mut instructions = Vec::new();

        // Reserve sensible counts upfront.
        // Fr types, typically there may be a few structs and blocks and some samplers.
        types.reserve(20);
        // For constants, there can be many of them.
        constants.reserve(200);
        // For variables, there can be many temporary ones.
        variables.reserve(200);
        // For functions, there are typically no more than a handful.
        functions.reserve(20);
        // For instructions (corresponding to register ids), hundreds in a shader are common.
        instructions.reserve(200);

        // Add the predefined constants to the respective maps so they aren't recreated.
        let float_constant_map = HashMap::from([
            (0.0_f32.to_bits(), CONSTANT_ID_FLOAT_ZERO),
            (1.0_f32.to_bits(), CONSTANT_ID_FLOAT_ONE),
            ((-1.0_f32).to_bits(), CONSTANT_ID_FLOAT_NEGATIVE_ONE),
            (0.5_f32.to_bits(), CONSTANT_ID_FLOAT_HALF),
        ]);
        let int_constant_map = HashMap::from([(0, CONSTANT_ID_INT_ZERO), (1, CONSTANT_ID_INT_ONE)]);
        let uint_constant_map =
            HashMap::from([(0, CONSTANT_ID_UINT_ZERO), (1, CONSTANT_ID_UINT_ONE)]);

        IRMeta {
            types,
            constants,
            variables,
            functions,
            instructions,
            global_variables: Vec::new(),
            main_function_id: None,
            image_type_map: HashMap::new(),
            array_type_map: HashMap::new(),
            pointer_type_map: HashMap::new(),
            float_constant_map,
            int_constant_map,
            uint_constant_map,
            composite_constant_map: HashMap::new(),
            shader_type,
            num_views: 0,
            early_fragment_tests: false,
            advanced_blend_equations: AdvancedBlendEquations::new(),
            tcs_vertices: 0,
            tes_primitive: TessellationPrimitive::Undefined,
            tes_vertex_spacing: TessellationSpacing::Undefined,
            tes_ordering: TessellationOrdering::Undefined,
            tes_point_mode: false,
            gs_primitive_in: GeometryPrimitive::Undefined,
            gs_primitive_out: GeometryPrimitive::Undefined,
            gs_invocations: 0,
            gs_max_vertices: 0,
            compute_local_size: [1, 1, 1],
            per_vertex_in_is_redeclared: false,
            per_vertex_out_is_redeclared: false,
            variables_pending_zero_initialization: HashSet::new(),
            reflection_info: reflection::Info::new(),
            uses_secondary_frag_data: false,
            samplers_used_with_texel_fetch: HashMap::new(),
            validator_options: ValidatorOptions::new(),
        }
    }

    pub fn all_types(&self) -> &Vec<Type> {
        &self.types
    }
    pub fn all_constants(&self) -> &Vec<Constant> {
        &self.constants
    }
    pub fn all_variables(&self) -> &Vec<Variable> {
        &self.variables
    }
    pub fn all_functions(&self) -> &Vec<Function> {
        &self.functions
    }
    pub fn all_functions_mut(&mut self) -> &mut Vec<Function> {
        &mut self.functions
    }
    pub fn all_global_variables(&self) -> &Vec<VariableId> {
        &self.global_variables
    }
    pub fn total_register_count(&self) -> u32 {
        self.instructions.len() as u32
    }
    pub fn prune_global_variables<Keep>(&mut self, keep: Keep)
    where
        Keep: Fn(VariableId, &Variable) -> bool,
    {
        self.global_variables.retain(|&id| {
            let should_keep = keep(id, &self.variables[id.id as usize]);
            if !should_keep {
                self.variables[id.id as usize].is_dead_code_eliminated = true;
                self.variables_pending_zero_initialization.remove(&id);
            }
            should_keep
        });
    }
    // Used by transformations that non-trivially modify the list of global variables.  Returns the
    // old list.
    pub fn replace_global_variables(&mut self, replacement: Vec<VariableId>) -> Vec<VariableId> {
        std::mem::replace(&mut self.global_variables, replacement)
    }

    pub fn get_main_function_id(&self) -> Option<FunctionId> {
        self.main_function_id
    }
    pub fn set_main_function_id(&mut self, main_id: FunctionId) {
        debug_assert!(self.main_function_id.is_none());
        self.main_function_id = Some(main_id);
    }

    pub fn get_shader_type(&self) -> ShaderType {
        self.shader_type
    }
    pub fn get_early_fragment_tests(&self) -> bool {
        self.early_fragment_tests
    }
    pub fn get_num_views(&self) -> u32 {
        self.num_views
    }
    pub fn get_advanced_blend_equations(&self) -> &AdvancedBlendEquations {
        &self.advanced_blend_equations
    }
    pub fn get_tcs_vertices(&self) -> u32 {
        self.tcs_vertices
    }
    pub fn get_tes_primitive(&self) -> TessellationPrimitive {
        self.tes_primitive
    }
    pub fn get_tes_vertex_spacing(&self) -> TessellationSpacing {
        self.tes_vertex_spacing
    }
    pub fn get_tes_ordering(&self) -> TessellationOrdering {
        self.tes_ordering
    }
    pub fn get_tes_point_mode(&self) -> bool {
        self.tes_point_mode
    }
    pub fn get_gs_primitive_in(&self) -> GeometryPrimitive {
        self.gs_primitive_in
    }
    pub fn get_gs_primitive_out(&self) -> GeometryPrimitive {
        self.gs_primitive_out
    }
    pub fn get_gs_invocations(&self) -> u32 {
        self.gs_invocations
    }
    pub fn get_gs_max_vertices(&self) -> u32 {
        self.gs_max_vertices
    }
    pub fn get_compute_local_size(&self) -> [u32; 3] {
        self.compute_local_size
    }
    pub fn is_per_vertex_in_redeclared(&self) -> bool {
        self.per_vertex_in_is_redeclared
    }
    pub fn is_per_vertex_out_redeclared(&self) -> bool {
        self.per_vertex_out_is_redeclared
    }

    pub fn set_early_fragment_tests(&mut self, value: bool) {
        self.early_fragment_tests = value;
    }
    pub fn set_num_views(&mut self, value: u32) {
        self.num_views = value;
    }
    pub fn add_advanced_blend_equations(&mut self, equations: AdvancedBlendEquations) {
        self.advanced_blend_equations.add(equations);
    }
    pub fn set_tcs_vertices(&mut self, value: u32) {
        self.tcs_vertices = value
    }
    pub fn set_tes_primitive(&mut self, value: TessellationPrimitive) {
        self.tes_primitive = value;
    }
    pub fn set_tes_vertex_spacing(&mut self, value: TessellationSpacing) {
        self.tes_vertex_spacing = value;
    }
    pub fn set_tes_ordering(&mut self, value: TessellationOrdering) {
        self.tes_ordering = value;
    }
    pub fn set_tes_point_mode(&mut self, value: bool) {
        self.tes_point_mode = value;
    }
    pub fn set_gs_primitive_in(&mut self, value: GeometryPrimitive) {
        self.gs_primitive_in = value;
    }
    pub fn set_gs_primitive_out(&mut self, value: GeometryPrimitive) {
        self.gs_primitive_out = value;
    }
    pub fn set_gs_invocations(&mut self, value: u32) {
        self.gs_invocations = value;
    }
    pub fn set_gs_max_vertices(&mut self, value: u32) {
        self.gs_max_vertices = value;
    }
    pub fn set_compute_local_size(&mut self, x: u32, y: u32, z: u32) {
        self.compute_local_size = [x, y, z];
    }
    pub fn on_per_vertex_in_redeclaration(&mut self) {
        self.per_vertex_in_is_redeclared = true;
    }
    pub fn on_per_vertex_out_redeclaration(&mut self) {
        self.per_vertex_out_is_redeclared = true;
    }
    pub fn get_validator_options(&self) -> &ValidatorOptions {
        &self.validator_options
    }
    pub fn get_validator_options_mut(&mut self) -> &mut ValidatorOptions {
        &mut self.validator_options
    }
    pub fn get_variables_pending_zero_initialization(&self) -> &HashSet<VariableId> {
        &self.variables_pending_zero_initialization
    }

    fn add_item_and_get_id<T>(items: &mut Vec<T>, new_item: T) -> u32 {
        let item_id = items.len() as u32;
        items.push(new_item);
        item_id
    }

    fn add_type_and_get_id(types: &mut Vec<Type>, type_desc: Type) -> TypeId {
        TypeId { id: Self::add_item_and_get_id(types, type_desc) }
    }

    pub fn add_constant_and_get_id(
        constants: &mut Vec<Constant>,
        constant: Constant,
    ) -> ConstantId {
        ConstantId { id: Self::add_item_and_get_id(constants, constant) }
    }

    // Returns a predefined type id, see TYPE_ID_* constants.
    pub fn get_basic_type_id(&self, basic_type: BasicType) -> TypeId {
        match basic_type {
            BasicType::Void => TYPE_ID_VOID,
            BasicType::Float => TYPE_ID_FLOAT,
            BasicType::Int => TYPE_ID_INT,
            BasicType::Uint => TYPE_ID_UINT,
            BasicType::Bool => TYPE_ID_BOOL,
            BasicType::AtomicCounter => TYPE_ID_ATOMIC_COUNTER,
            BasicType::YuvCscStandard => TYPE_ID_YUV_CSC_STANDARD,
        }
    }

    // Returns a predefined type id for vectors, see TYPE_ID_* constants.
    pub fn get_vector_type_id(&self, basic_type: BasicType, vector_size: u32) -> TypeId {
        debug_assert!((2..=4).contains(&vector_size));

        let offset = vector_size - 2;

        match basic_type {
            BasicType::Float => TypeId { id: TYPE_ID_VEC2.id + offset },
            BasicType::Int => TypeId { id: TYPE_ID_IVEC2.id + offset },
            BasicType::Uint => TypeId { id: TYPE_ID_UVEC2.id + offset },
            BasicType::Bool => TypeId { id: TYPE_ID_BVEC2.id + offset },
            _ => panic!("Internal error: Not a vector-able type"),
        }
    }

    // Returns a vectors type id based on the given element.
    pub fn get_vector_type_id_from_element_id(
        &self,
        element_type_id: TypeId,
        vector_size: u32,
    ) -> TypeId {
        match element_type_id {
            TYPE_ID_FLOAT => self.get_vector_type_id(BasicType::Float, vector_size),
            TYPE_ID_INT => self.get_vector_type_id(BasicType::Int, vector_size),
            TYPE_ID_UINT => self.get_vector_type_id(BasicType::Uint, vector_size),
            TYPE_ID_BOOL => self.get_vector_type_id(BasicType::Bool, vector_size),
            _ => panic!("Internal error: Not a vector-able type"),
        }
    }

    // Returns a predefined type id for matrices, see TYPE_ID_* constants.
    pub fn get_matrix_type_id(&self, column_count: u32, row_count: u32) -> TypeId {
        debug_assert!((2..=4).contains(&column_count));
        debug_assert!((2..=4).contains(&row_count));

        let offset = (column_count - 2) * 3 + (row_count - 2);
        TypeId { id: TYPE_ID_MAT2.id + offset }
    }

    // TODO(http://anglebug.com/349994211): get_image_type_id, get_array_type_id,
    // get_unsized_array_type_id, and get_constant_* are very similar.  Maybe they can be
    // templatized + some lambdas
    pub fn get_image_type_id(
        &mut self,
        basic_type: ImageBasicType,
        image_type: ImageType,
    ) -> TypeId {
        // Look up the image type; if one doesn't exist, create it.
        *self.image_type_map.entry((basic_type, image_type)).or_insert_with(|| {
            Self::add_type_and_get_id(&mut self.types, Type::new_image(basic_type, image_type))
        })
    }

    pub fn get_struct_type_id(
        &mut self,
        name: Name,
        fields: Vec<Field>,
        specialization: StructSpecialization,
    ) -> TypeId {
        // Note: this should only make new types, not used as a way to look up a struct, that ID
        // should already be known.
        Self::add_type_and_get_id(&mut self.types, Type::new_struct(name, fields, specialization))
    }

    pub fn get_unsized_array_type_id(&mut self, element_type_id: TypeId) -> TypeId {
        // Look up the array type; if one doesn't exist, create it.  Size of 0 is used in the key
        // when the array is unsized.
        *self.array_type_map.entry((element_type_id, 0)).or_insert_with(|| {
            Self::add_type_and_get_id(&mut self.types, Type::new_unsized_array(element_type_id))
        })
    }

    pub fn get_array_type_id(&mut self, element_type_id: TypeId, array_size: u32) -> TypeId {
        // Look up the array type; if one doesn't exist, create it.
        *self.array_type_map.entry((element_type_id, array_size)).or_insert_with(|| {
            Self::add_type_and_get_id(&mut self.types, Type::new_array(element_type_id, array_size))
        })
    }

    pub fn get_pointer_type_id(&mut self, pointee_type_id: TypeId) -> TypeId {
        // Look up the pointer type; if one doesn't exist, create it.
        *self.pointer_type_map.entry(pointee_type_id).or_insert_with(|| {
            Self::add_type_and_get_id(&mut self.types, Type::new_pointer(pointee_type_id))
        })
    }

    pub fn get_constant_float(&mut self, value: f32) -> ConstantId {
        // Look up the float constant; if one doesn't exist, create it.
        *self.float_constant_map.entry(value.to_bits()).or_insert_with(|| {
            Self::add_constant_and_get_id(&mut self.constants, Constant::new_float(value))
        })
    }
    pub fn get_constant_float_typed(&mut self, value: f32, precision: Precision) -> TypedId {
        // `float` needs a precision
        debug_assert!(precision != Precision::NotApplicable);
        TypedId::from_constant_id(self.get_constant_float(value), TYPE_ID_FLOAT, precision)
    }

    pub fn get_constant_int(&mut self, value: i32) -> ConstantId {
        // Look up the int constant; if one doesn't exist, create it.
        *self.int_constant_map.entry(value).or_insert_with(|| {
            Self::add_constant_and_get_id(&mut self.constants, Constant::new_int(value))
        })
    }
    pub fn get_constant_int_typed(&mut self, value: i32, precision: Precision) -> TypedId {
        // `int` needs a precision
        debug_assert!(precision != Precision::NotApplicable);
        TypedId::from_constant_id(self.get_constant_int(value), TYPE_ID_INT, precision)
    }
    pub fn get_constant_ivec4_typed(
        &mut self,
        r: i32,
        g: i32,
        b: i32,
        a: i32,
        precision: Precision,
    ) -> TypedId {
        // `ivec4` needs a precision
        debug_assert!(precision != Precision::NotApplicable);
        let r = self.get_constant_int(r);
        let g = self.get_constant_int(g);
        let b = self.get_constant_int(b);
        let a = self.get_constant_int(a);
        self.get_constant_composite_typed(TYPE_ID_IVEC4, vec![r, g, b, a], precision)
    }

    pub fn get_constant_uint(&mut self, value: u32) -> ConstantId {
        // Look up the int constant; if one doesn't exist, create it.
        *self.uint_constant_map.entry(value).or_insert_with(|| {
            Self::add_constant_and_get_id(&mut self.constants, Constant::new_uint(value))
        })
    }
    pub fn get_constant_uint_typed(&mut self, value: u32, precision: Precision) -> TypedId {
        // `uint` needs a precision
        debug_assert!(precision != Precision::NotApplicable);
        TypedId::from_constant_id(self.get_constant_uint(value), TYPE_ID_UINT, precision)
    }
    pub fn get_constant_uvec4_typed(
        &mut self,
        r: u32,
        g: u32,
        b: u32,
        a: u32,
        precision: Precision,
    ) -> TypedId {
        // `uvec4` needs a precision
        debug_assert!(precision != Precision::NotApplicable);
        let r = self.get_constant_uint(r);
        let g = self.get_constant_uint(g);
        let b = self.get_constant_uint(b);
        let a = self.get_constant_uint(a);
        self.get_constant_composite_typed(TYPE_ID_UVEC4, vec![r, g, b, a], precision)
    }

    pub fn get_constant_yuv_csc_standard(&mut self, value: YuvCscStandard) -> ConstantId {
        match value {
            YuvCscStandard::Itu601 => CONSTANT_ID_YUV_CSC_ITU601,
            YuvCscStandard::Itu601FullRange => CONSTANT_ID_YUV_CSC_ITU601_FULL_RANGE,
            YuvCscStandard::Itu709 => CONSTANT_ID_YUV_CSC_ITU709,
        }
    }
    pub fn get_constant_yuv_csc_standard_typed(
        &mut self,
        value: YuvCscStandard,
        precision: Precision,
    ) -> TypedId {
        // `yuv_csc_standard` does not need a precision
        debug_assert!(precision == Precision::NotApplicable);
        TypedId::from_constant_id(
            self.get_constant_yuv_csc_standard(value),
            TYPE_ID_YUV_CSC_STANDARD,
            precision,
        )
    }

    pub fn get_constant_bool(&mut self, value: bool) -> ConstantId {
        // Bool constants are predefined
        if value { CONSTANT_ID_TRUE } else { CONSTANT_ID_FALSE }
    }
    pub fn get_constant_bool_typed(&mut self, value: bool, precision: Precision) -> TypedId {
        // `bool` does not need a precision
        debug_assert!(precision == Precision::NotApplicable);

        TypedId::from_constant_id(self.get_constant_bool(value), TYPE_ID_BOOL, precision)
    }

    pub fn get_constant_composite(
        &mut self,
        type_id: TypeId,
        components: Vec<ConstantId>,
    ) -> ConstantId {
        // Look up the composite constant; if one doesn't exist, create it.
        *self.composite_constant_map.entry((type_id, components.clone())).or_insert_with(|| {
            Self::add_constant_and_get_id(
                &mut self.constants,
                Constant::new_composite(type_id, components),
            )
        })
    }
    pub fn get_constant_composite_typed(
        &mut self,
        type_id: TypeId,
        components: Vec<ConstantId>,
        precision: Precision,
    ) -> TypedId {
        if util::is_precision_applicable_to_type(self, type_id) {
            debug_assert!(precision != Precision::NotApplicable)
        } else {
            debug_assert!(precision == Precision::NotApplicable);
        }

        TypedId::from_constant_id(
            self.get_constant_composite(type_id, components),
            type_id,
            precision,
        )
    }

    pub fn dead_code_eliminate_variable(&mut self, id: VariableId) {
        // Mark the variable as eliminated.
        // Also remove it from pending initialization list.
        // If the variable is referenced in other parts of the IR, it is expected to already be
        // removed.
        self.variables[id.id as usize].is_dead_code_eliminated = true;
        self.variables_pending_zero_initialization.remove(&id);
    }
    pub fn dead_code_eliminate_constant(&mut self, id: ConstantId) {
        // Don't dead-code-eliminate predefined constants, they may be referenced by future
        // transformations.
        if id.id <= MAX_PREDEFINED_CONSTANT_ID {
            return;
        }

        // Mark the constant as dead-code-eliminated.
        let constant = &mut self.constants[id.id as usize];
        constant.is_dead_code_eliminated = true;

        // Remove the constant from the constant map, so this id is never returned in future
        // lookups.
        match constant.value {
            ConstantValue::Float(f) => {
                self.float_constant_map.remove(&f.to_bits());
            }
            ConstantValue::Int(i) => {
                self.int_constant_map.remove(&i);
            }
            ConstantValue::Uint(u) => {
                self.uint_constant_map.remove(&u);
            }
            ConstantValue::Bool(_) | ConstantValue::YuvCsc(_) => {
                // Nothing to do, all possible values are predefined.
            }
            ConstantValue::Composite(ref components) => {
                self.composite_constant_map.remove(&(constant.type_id, components.clone()));
            }
        };
    }
    pub fn dead_code_eliminate_type(&mut self, id: TypeId) {
        // Don't dead-code-eliminate predefined types, they may be referenced by future
        // transformations.
        if id.id <= MAX_PREDEFINED_TYPE_ID {
            return;
        }

        let type_info = &mut self.types[id.id as usize];

        // Remove the type from the type map, so this id is never returned in future lookups.
        match *type_info {
            Type::Image(basic_type, image_type) => {
                self.image_type_map.remove(&(basic_type, image_type));
            }
            Type::Array(element_type_id, count) => {
                self.array_type_map.remove(&(element_type_id, count));
            }
            Type::UnsizedArray(element_type_id) => {
                self.array_type_map.remove(&(element_type_id, 0));
            }
            Type::Pointer(pointee_type_id) => {
                self.pointer_type_map.remove(&pointee_type_id);
            }
            _ => {}
        }

        // Mark the type as dead-code-eliminated.
        *type_info = Type::DeadCodeEliminated;
    }

    // Generate the "null" value of a given type.  That is 0 for numeric types, false for boolean,
    // etc.
    pub fn get_constant_scalar_null(&mut self, basic_type: BasicType) -> ConstantId {
        match basic_type {
            BasicType::Void => panic!("Internal error: Cannot create a null value of type void"),
            BasicType::AtomicCounter => {
                panic!("Internal error: Cannot create a null value of type atomicCounter")
            }
            BasicType::Float => CONSTANT_ID_FLOAT_ZERO,
            BasicType::Int => CONSTANT_ID_INT_ZERO,
            BasicType::Uint => CONSTANT_ID_UINT_ZERO,
            BasicType::Bool => CONSTANT_ID_FALSE,
            BasicType::YuvCscStandard => CONSTANT_ID_YUV_CSC_ITU601,
        }
    }
    pub fn get_constant_null(&mut self, type_id: TypeId) -> ConstantId {
        match self.get_type(type_id) {
            &Type::Scalar(basic_type) => self.get_constant_scalar_null(basic_type),
            &Type::Vector(component_type_id, count)
            | &Type::Matrix(component_type_id, count)
            | &Type::Array(component_type_id, count) => {
                let null_component = self.get_constant_null(component_type_id);
                self.get_constant_composite(
                    type_id,
                    std::iter::repeat_n(null_component, count as usize).collect(),
                )
            }
            Type::Struct(_, fields, StructSpecialization::Struct) => {
                let fields = fields.iter().map(|field| field.type_id).collect::<Vec<_>>();
                let components = fields
                    .iter()
                    .map(|&field_type_id| self.get_constant_null(field_type_id))
                    .collect();
                self.get_constant_composite(type_id, components)
            }
            Type::Struct(..) => {
                panic!("Internal error: Cannot create a null value of interface block type")
            }
            Type::UnsizedArray(_) => {
                panic!("Internal error: Cannot create a null value of unsized array type")
            }
            Type::Pointer(_) => {
                panic!("Internal error: Cannot create a null value of pointer type")
            }
            Type::Image(..) => panic!("Internal error: Cannot create a null value of image type"),
            Type::DeadCodeEliminated => {
                panic!("Internal error: Cannot create a null value of dead-code-eliminated type")
            }
        }
    }
    pub fn get_constant_null_typed(&mut self, type_id: TypeId, precision: Precision) -> TypedId {
        if util::is_precision_applicable_to_type(self, type_id) {
            debug_assert!(precision != Precision::NotApplicable)
        } else {
            debug_assert!(precision == Precision::NotApplicable);
        }
        TypedId::from_constant_id(self.get_constant_null(type_id), type_id, precision)
    }

    pub fn add_variable(&mut self, variable: Variable) -> VariableId {
        VariableId { id: Self::add_item_and_get_id(&mut self.variables, variable) }
    }
    pub fn declare_variable(
        &mut self,
        name: Name,
        type_id: TypeId,
        precision: Precision,
        precise: bool,
        decorations: Decorations,
        built_in: Option<BuiltIn>,
        initializer: Option<ConstantId>,
        scope: VariableScope,
    ) -> (VariableId, TypedId) {
        // Automatically turn the type into a pointer if not already.  Typically the given type is
        // not a pointer, but it could sometimes be if we're duplicating an existing variable and
        // the pointer type is readily available.
        let type_id = if self.get_type(type_id).is_pointer() {
            type_id
        } else {
            self.get_pointer_type_id(type_id)
        };
        let var = Variable::new(
            name,
            type_id,
            precision,
            precise,
            decorations,
            built_in,
            initializer,
            scope,
        );
        let variable_id = self.add_variable(var);

        if scope == VariableScope::Global {
            self.global_variables.push(variable_id);
        }

        (variable_id, TypedId::new(Id::new_variable(variable_id), type_id, precision))
    }
    // Used only by builder.rs.  Transformations should not create const variables, but instead
    // just use constants.
    pub fn declare_const_variable(
        &mut self,
        name: Name,
        type_id: TypeId,
        precision: Precision,
        precise: bool,
    ) -> VariableId {
        // Automatically turn the type into a pointer
        debug_assert!(!self.get_type(type_id).is_pointer());
        let type_id = self.get_pointer_type_id(type_id);
        let var = Variable::new_const(name, type_id, precision, precise);
        // No need to add the variable to any scope, because they are always replaced by their
        // constant value in the IR.
        self.add_variable(var)
    }
    // Short-hand for declaring a shader-private (global or local) variable.
    pub fn declare_private_variable(
        &mut self,
        name: Name,
        type_id: TypeId,
        precision: Precision,
        initializer: Option<ConstantId>,
        scope: VariableScope,
    ) -> (VariableId, TypedId) {
        self.declare_variable(
            name,
            type_id,
            precision,
            false,
            Decorations::new_none(),
            None,
            initializer,
            scope,
        )
    }
    pub fn get_built_in_variable(&self, built_in: BuiltIn) -> Option<VariableId> {
        self.global_variables
            .iter()
            .find(|&id| matches!(self.get_variable(*id).built_in, Some(value) if value == built_in))
            .copied()
    }
    pub fn declare_built_in_variable(
        &mut self,
        type_id: TypeId,
        precision: Precision,
        built_in: BuiltIn,
    ) -> (VariableId, TypedId) {
        self.declare_variable(
            Name::new_exact(b""),
            type_id,
            precision,
            false,
            Decorations::new_none(),
            Some(built_in),
            None,
            VariableScope::Global,
        )
    }
    // If already declared, return a built-in variable, otherwise declare it.  Used by
    // transformations to reference a built-in that the shader might not have originally used.
    //
    // There are very few built-in's that the transformations may declare and their
    // type/precision/etc is baked here (instead of autogenerated from builtin_variables.json).
    pub fn get_or_declare_built_in_variable(&mut self, built_in: BuiltIn) -> (VariableId, TypedId) {
        if let Some(variable_id) = self.get_built_in_variable(built_in) {
            (variable_id, TypedId::from_variable_id(self, variable_id))
        } else {
            let (type_id, precision) = match built_in {
                // Note: gl_FragCoord is mediump in ESSL 100, but highp in ESSL 300+.  Declare it
                // as highp to conform to newer standards.
                BuiltIn::FragCoord => (TYPE_ID_VEC4, Precision::High),
                BuiltIn::BaseVertex | BuiltIn::InstanceID | BuiltIn::LayerOut => {
                    (TYPE_ID_INT, Precision::High)
                }
                _ => panic!("Internal error: Unexpected built-in declared by transformations"),
            };

            self.declare_built_in_variable(type_id, precision, built_in)
        }
    }
    // Declare a global variable to cache the contents of an interface variable.  The original
    // variable is replaced with the global variable and a new id is assigned to the interface
    // variable and returned.  This way, the shader does not need to be modified except for
    // possibly writing to the cache variable at the start of shader and reading from it at the
    // end.  If requested, the original variable's type is overridden with a given type.
    pub fn declare_cached_global_for_variable(
        &mut self,
        variable_id: VariableId,
        cache_name: &'static IrStr,
        original_variable_type_override: Option<TypeId>,
    ) -> (VariableId, TypedId) {
        let variable = self.get_variable_mut(variable_id);

        // Replace the variable with a private global.
        let original_name = std::mem::replace(&mut variable.name, Name::new_temp(cache_name));
        let type_id = original_variable_type_override.unwrap_or(variable.type_id);
        let precision = variable.precision;
        let precise = variable.precise;
        let original_decorations =
            std::mem::replace(&mut variable.decorations, Decorations::new_none());
        let original_built_in = std::mem::take(&mut variable.built_in);
        let is_static_use = variable.is_static_use;
        debug_assert!(variable.initializer.is_none());
        debug_assert!(variable.scope == VariableScope::Global);
        debug_assert!(!variable.is_const);
        debug_assert!(!variable.is_dead_code_eliminated);

        // Create a new variable for the original one.
        let (new_id, new_typed_id) = self.declare_variable(
            original_name,
            type_id,
            precision,
            precise,
            original_decorations,
            original_built_in,
            None,
            VariableScope::Global,
        );
        if is_static_use {
            self.get_variable_mut(new_id).is_static_use = true;
        }

        (new_id, new_typed_id)
    }

    // Used only by builder.rs.  Transformations should set the initializer at the same time as
    // declaring the variable with `declare_variable`.
    pub fn set_variable_initializer(&mut self, id: VariableId, constant_id: ConstantId) {
        debug_assert!(self.variables[id.id as usize].initializer.is_none());
        self.variables[id.id as usize].initializer = Some(constant_id);
        self.on_variable_initialized(id);
    }
    pub fn on_variable_initialized(&mut self, id: VariableId) {
        // Now that the initializer is visited (during parse), the variable won't need
        // zero-initialization.
        self.variables_pending_zero_initialization.remove(&id);
    }
    pub fn require_variable_zero_initialization(&mut self, id: VariableId) {
        debug_assert!(!self.variable_needs_zero_initialization(id));
        self.variables_pending_zero_initialization.insert(id);
    }
    pub fn variable_needs_zero_initialization(&self, id: VariableId) -> bool {
        self.variables_pending_zero_initialization.contains(&id)
    }
    pub fn on_variable_zero_initialization_done(&mut self, id: VariableId) {
        debug_assert!(self.variable_needs_zero_initialization(id));
        self.variables_pending_zero_initialization.remove(&id);
    }

    pub fn add_function(&mut self, function: Function) -> FunctionId {
        FunctionId { id: IRMeta::add_item_and_get_id(&mut self.functions, function) }
    }

    pub fn get_type(&self, type_id: TypeId) -> &Type {
        // TODO(http://anglebug.com/349994211): this may be in a hot loop, do unsafe lookup +
        // debug_assert when outside Chrome?  Same with other getters.  Need to measure if it
        // impacts performance.
        &self.types[type_id.id as usize]
    }
    pub fn get_type_mut(&mut self, type_id: TypeId) -> &mut Type {
        &mut self.types[type_id.id as usize]
    }
    pub fn get_constant(&self, constant_id: ConstantId) -> &Constant {
        &self.constants[constant_id.id as usize]
    }
    pub fn get_constant_mut(&mut self, constant_id: ConstantId) -> &mut Constant {
        &mut self.constants[constant_id.id as usize]
    }
    pub fn get_variable(&self, variable_id: VariableId) -> &Variable {
        &self.variables[variable_id.id as usize]
    }
    pub fn get_variable_mut(&mut self, variable_id: VariableId) -> &mut Variable {
        &mut self.variables[variable_id.id as usize]
    }
    pub fn get_function(&self, function_id: FunctionId) -> &Function {
        &self.functions[function_id.id as usize]
    }
    pub fn get_function_mut(&mut self, function_id: FunctionId) -> &mut Function {
        &mut self.functions[function_id.id as usize]
    }
    pub fn get_instruction(&self, register_id: RegisterId) -> &Instruction {
        &self.instructions[register_id.id as usize]
    }
    pub fn get_instruction_mut(&mut self, register_id: RegisterId) -> &mut Instruction {
        &mut self.instructions[register_id.id as usize]
    }
    pub fn get_aliased_id(&self, register_id: RegisterId) -> TypedId {
        // Follow `Alias`es of the instruction to get to the origin of the id.
        // Useful when analyzing / transforming the IR.
        let instruction = &self.instructions[register_id.id as usize];
        if let OpCode::Alias(alias_id) = instruction.op {
            match alias_id.id {
                Id::Register(alias_id) => self.get_aliased_id(alias_id),
                _ => alias_id,
            }
        } else {
            TypedId::from_register_id(instruction.result)
        }
    }
    pub fn replace_instruction(&mut self, to_replace: RegisterId, replace_by: RegisterId) {
        // Takes an instruction with ID `replace_by` and makes the instruction `to_replace` contain
        // that instead.  This is used by transformations to change an instruction without
        // affecting its result ID, and therefore no need to replicate an ID change throughout the
        // IR.
        self.instructions.swap(to_replace.id as usize, replace_by.id as usize);
        // Make sure the replacing instruction has the id of the one being replaced.  The other is
        // not worth correcting as it is a dead ID.
        self.instructions[to_replace.id as usize].result.id = to_replace;

        // The `replace_by` ID should no longer be used, it refers to an instruction that is
        // technically thrown away.  If possible, actually throw it away.
        if replace_by.id as usize + 1 == self.instructions.len() {
            self.instructions.pop();
        }
    }
    pub fn assign_new_register_to_instruction(&mut self, to_replace: RegisterId) -> RegisterId {
        // Used to change the ID of an instruction with a new one.  This is used by transformations
        // to make the instruction produce a new ID, let that be post-processed and eventually
        // have another instruction produce the original ID (using `replace_instruction` above).
        // In this way, the rest of the IR does not need to be modified to take the transformations
        // into account.
        let new_id = RegisterId { id: self.instructions.len() as u32 };

        // Take the instruction out and place a bogus instruction in its place.
        let mut instruction = std::mem::replace(
            &mut self.instructions[to_replace.id as usize],
            Instruction::new(
                OpCode::NextBlock,
                TypedRegisterId::new(to_replace, TYPE_ID_VOID, Precision::NotApplicable),
            ),
        );

        // Change the result of the instruction and place it in the instruction list.
        instruction.result.id = new_id;
        self.instructions.push(instruction);
        new_id
    }

    pub fn new_register(
        &mut self,
        op: OpCode,
        type_id: TypeId,
        precision: Precision,
    ) -> TypedRegisterId {
        let new_id = RegisterId { id: self.instructions.len() as u32 };
        let typed_id = TypedRegisterId::new(new_id, type_id, precision);
        self.instructions.push(Instruction::new(op, typed_id));
        typed_id
    }

    // Given a matrix, vector or scalar type id, retrieves the scalar type of their components.
    pub fn get_scalar_type(&self, type_id: TypeId) -> TypeId {
        let type_info = self.get_type(type_id);
        let element_type_id = type_info.get_element_type_id().unwrap_or(type_id);
        let element_type_info = self.get_type(element_type_id);
        element_type_info.get_element_type_id().unwrap_or(element_type_id)
    }

    // Given a pointer type, retrieves the type it points to.
    pub fn get_pointee_type(&self, type_id: TypeId) -> TypeId {
        let type_info = self.get_type(type_id);
        debug_assert!(type_info.is_pointer());
        type_info.get_element_type_id().unwrap()
    }

    // Given an array type, retrieves its base element.
    pub fn get_base_element_type(&self, type_id: TypeId) -> TypeId {
        debug_assert!(!self.get_type(type_id).is_pointer());

        let mut type_id = type_id;
        while let Type::Array(element_id, _) | Type::UnsizedArray(element_id) =
            self.get_type(type_id)
        {
            type_id = *element_id;
        }

        type_id
    }

    // For some transformations, it matters if some built-in is statically used, even if it's
    // dead-code eliminated.  Calculate that before DCE.
    pub fn cache_built_in_static_use_before_dce(&mut self) {
        self.uses_secondary_frag_data =
            self.get_built_in_variable(BuiltIn::SecondaryFragDataEXT).is_some();
    }
    pub fn uses_secondary_frag_data(&self) -> bool {
        self.uses_secondary_frag_data
    }

    pub fn mark_texel_fetch_use(&mut self, variable_id: VariableId, fields: &[u32]) {
        let mut subfields = self
            .samplers_used_with_texel_fetch
            .entry(variable_id)
            .or_insert(FieldsUsedWithTexelFetch::new());
        for &field in fields {
            subfields = subfields.subfields.entry(field).or_insert(FieldsUsedWithTexelFetch::new());
        }
    }

    pub fn take_reflection_info(&mut self) -> reflection::Info {
        std::mem::replace(&mut self.reflection_info, reflection::Info::new())
    }
}

pub struct IR {
    pub meta: IRMeta,
    // The first block of the function for each function id.  This is the root of the block graph.
    // If this block doesn't exist, the function has been dead-code-eliminated.
    //
    // This is separate from IRMeta so that can be mutated while the function blocks are traversed.
    pub function_entries: Vec<Option<Block>>,
}

impl IR {
    pub fn new(shader_type: ShaderType) -> IR {
        IR { meta: IRMeta::new(shader_type), function_entries: Vec::with_capacity(20) }
    }

    pub fn set_function_entry(&mut self, id: FunctionId, entry: Block) {
        if id.id as usize >= self.function_entries.len() {
            self.function_entries.resize_with(id.id as usize + 1, || None);
        }
        debug_assert!(self.function_entries[id.id as usize].is_none());
        self.function_entries[id.id as usize] = Some(entry);
    }

    pub fn dead_code_eliminate_function(&mut self, id: FunctionId) {
        self.function_entries[id.id as usize] = None;
    }

    // By prepending code to main, it will run at the start of the shader.
    pub fn prepend_to_main(&mut self, block: Block) {
        let main_function_id = self.meta.get_main_function_id().unwrap();
        let main_entry = self.function_entries[main_function_id.id as usize].as_mut().unwrap();
        main_entry.prepend_code(block);
    }

    // By appending code to main, it will run at the end of the shader unless the shader is
    // discarded.
    //
    // Note that appending to main only correctly has this effect if `main` itself does not include
    // early `return` or any `discard` branches.  The builder wraps `main` in a helper function if
    // so, such that code appended to the final `main` always runs to the last instruction (again,
    // assuming the fragment is not `discard`ed).
    pub fn append_to_main(&mut self, block: Block) {
        let main_function_id = self.meta.get_main_function_id().unwrap();
        let main_entry = self.function_entries[main_function_id.id as usize].as_mut().unwrap();
        main_entry.append_code(block);
    }

    pub fn collect_reflection_info(
        &mut self,
        options: &reflection::Options,
        active_interface_variables: &HashSet<VariableId>,
    ) {
        self.meta.reflection_info = reflection::collect_info(
            self,
            options,
            active_interface_variables,
            &self.meta.samplers_used_with_texel_fetch,
        );
    }
}

// Helper macro to run validation on the IR
macro_rules! validate {
    ($ir:expr, $previous_operation:expr) => {
        #[cfg(debug_assertions)]
        $crate::validator::validate($ir, $previous_operation);
    };
}
pub(crate) use validate;
