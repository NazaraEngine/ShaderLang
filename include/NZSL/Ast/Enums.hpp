// Copyright (C) 2026 Jérôme "SirLynix" Leclercq (lynix680@gmail.com)
// This file is part of the "Nazara Shading Language" project
// For conditions of distribution and use, see copyright notice in Config.hpp

#pragma once

#ifndef NZSL_AST_ENUMS_HPP
#define NZSL_AST_ENUMS_HPP

#include <NazaraUtils/Flags.hpp>
#include <NZSL/Config.hpp>

namespace nzsl::Ast
{
	enum class AssignType
	{
		// Next free ID: 8 (don't forget to update Max)
		Simple             = 0, //< a = b
		CompoundAdd        = 1, //< a += b
		CompoundDivide     = 2, //< a /= b
		CompoundModulo     = 7, //< a %= b
		CompoundMultiply   = 3, //< a *= b
		CompoundLogicalAnd = 4, //< a &&= b
		CompoundLogicalOr  = 5, //< a ||= b
		CompoundSubtract   = 6, //< a -= b

		Max = CompoundModulo
	};

	constexpr bool EnableEnumAsNzFlags(AssignType) { return true; }

	using AssignTypeMask = Nz::Flags<AssignType>;

	constexpr AssignTypeMask AssignType_All = AssignTypeMask(AssignTypeMask::ValueMask);

	enum class AttributeType
	{
		// Next free ID: 20
		AutoBinding        = 17, //< Incremental binding index (external block only)
		Author             = 12, //< Module author (module statement only) - has argument version string
		Binding            =  0, //< Binding (external var only) - has argument index
		Builtin            =  1, //< Builtin (struct member only) - has argument type
		Cond               =  2, //< Conditional compilation option - has argument expr
		DepthWrite         =  3, //< Depth write mode (function only) - has argument type
		Description        = 13, //< Module description (module statement only) - has argument version string
		EarlyFragmentTests =  4, //< Entry point (function only) - has argument on/off
		Entry              =  5, //< Entry point (function only) - has argument type
		Export             =  6, //< Exported (external block, function and struct only)
		Feature            = 15, //< Feature (module statement) - has argument feature
		Interp             = 19, //< Interpolation (struct member only) - has argument interpolation qualifier
		LangVersion        =  9, //< NZSL version (module statement) - has argument version string
		License            = 14, //< Module license (module statement) - has argument version string
		Layout             =  7, //< Struct layout (struct only) - has argument style
		Location           =  8, //< Location (struct member only) - has argument index
		Set                = 10, //< Binding set (external var only) - has argument index
		Tag                = 16, //< Tag (external block and external var only) - has argument string
		Unroll             = 11, //< Unroll (for/for each only) - has argument mode
		Workgroup          = 18, //< Work group size (function only) - has arguments X, Y, Z
	};

	enum class BinaryType
	{
		// Next free ID: 18
		Add        = 0,  //< +
		BitwiseAnd = 13, //< &
		BitwiseOr  = 14, //< |
		BitwiseXor = 15, //< ^
		CompEq     = 1,  //< ==
		CompGe     = 2,  //< >=
		CompGt     = 3,  //< >
		CompLe     = 4,  //< <=
		CompLt     = 5,  //< <
		CompNe     = 6,  //< <=
		Divide     = 7,  //< /
		LogicalAnd = 9,  //< &&
		LogicalOr  = 10, //< ||
		Modulo     = 12, //< %
		Multiply   = 8,  //< *
		ShiftLeft  = 16, //< <<
		ShiftRight = 17, //< >>
		Subtract   = 11, //< -
	};

	enum class BuiltinEntry
	{
		// Next free ID: 14           -- GLSL / SPIR-V
		BaseInstance            =  3, // gl_BaseInstance (GLSL 450) / BaseInstance (SPIR-V 1.3)
		BaseVertex              =  4, // gl_BaseVertex (GLSL 450) / BaseVertex (SPIR-V 1.3)
		DrawIndex               =  5, // gl_DrawID (GLSL 450) / DrawIndex (SPIR-V 1.3)
		FragCoord               =  1, // gl_FragCoord / FragCoord
		FragDepth               =  2, // gl_FragDepth / FragDepth
		FrontFacing             = 13, // gl_FrontFacing / FrontFacing
		GlocalInvocationIndices = 12, // gl_GlobalInvocationID / GlobalInvocationId
		InstanceIndex           =  6, // gl_InstanceIndex (or gl_BaseInstance + gl_InstanceID) / InstanceIndex
		LocalInvocationIndex    = 11, // gl_LocalInvocationIndex / LocalInvocationIndex
		LocalInvocationIndices  = 10, // gl_LocalInvocationID / LocalInvocationId
		VertexIndex             =  7, // gl_VertexID - gl_VertexIndex / VertexId
		VertexPosition          =  0, // gl_Position / Position
		WorkgroupCount          =  8, // gl_NumWorkGroups / NumWorkgroups
		WorkgroupIndices        =  9, // gl_WorkGroupID / WorkgroupId
	};

	enum class DepthWriteMode
	{
		Greater   = 0,
		Less      = 1,
		Replace   = 2,
		Unchanged = 3,
	};

	enum class ExpressionCategory
	{
		Constant,  //< constants values or literals
		Temporary, //< temporary result, for example the result of a function call
		Variable   //< a variable
	};

	enum class IdentifierCategory
	{
		Alias,
		Constant,
		ExternalBlock,
		ExternalVariable,
		Field,
		Function,
		Intrinsic,
		Module,
		Option,
		Parameter,
		ReservedName,
		Struct,
		Type,
		Unresolved,
		Variable,
		WorkgroupSharedBlock,
		WorkgroupSharedVariable
	};

	enum class IdentifierType
	{
		// Next free index: 10
		Alias            = 0,
		Constant         = 1,
		ExternalBlock    = 2,
		Function         = 3,
		Intrinsic        = 4,
		Module           = 5,
		Struct           = 6,
		Type             = 7,
		Unresolved       = 8,
		Variable         = 9
	};

	enum class InterpolationQualifier
	{
		Flat          = 0,
		NoPerspective = 1,
		Smooth        = 2
	};

	enum class IntrinsicType
	{
		// Next free index: 94
		Abs                               = 31,
		All                               = 48,
		Any                               = 49,
		ArcCos                            = 21,
		ArcCosh                           = 22,
		ArcSin                            = 19,
		ArcSinh                           = 20,
		ArcTan                            = 24,
		ArcTan2                           = 25,
		ArcTanh                           = 23,
		ArraySize                         = 10,
		AtomicAdd                         = 65,
		AtomicAnd                         = 66,
		AtomicCompareExchange             = 67,
		AtomicExchange                    = 68,
		AtomicMax                         = 69,
		AtomicMin                         = 70,
		AtomicOr                          = 71,
		AtomicSub                         = 72,
		AtomicXor                         = 73,
		BitcastSelector                   = 91,
		BitcastFloat32                    = 92,
		BitcastInt32                      = 93,
		BitcastUInt32                     = 94,
		//ControlBarrierSubgroup            = 74,
		ControlBarrierWorkgroup           = 75,
		//ControlAndMemoryBarrierSubgroup   = 76,
		ControlAndMemoryBarrierWorkgroup  = 77,
		Ceil                              = 34,
		Clamp                             = 41,
		Clamp01                           = 90,
		Cos                               = 15,
		Cosh                              = 16,
		CrossProduct                      = 0,
		DegToRad                          = 37,
		Ddx                               = 55,
		DdxCoarse                         = 56,
		DdxFine                           = 57,
		Ddy                               = 58,
		DdyCoarse                         = 59,
		DdyFine                           = 60,
		Distance                          = 46,
		DotProduct                        = 1,
		Exp                               = 7,
		Exp2                              = 40,
		Floor                             = 33,
		Fract                             = 35,
		Fwidth                            = 61,
		FwidthCoarse                      = 62,
		FwidthFine                        = 63,
		InverseSqrt                       = 26,
		IsInf                             = 51,
		IsNaN                             = 52,
		Length                            = 3,
		Lerp                              = 42,
		Log                               = 38,
		Log2                              = 39,
		MatrixInverse                     = 11,
		MatrixTranspose                   = 12,
		Max                               = 4,
		MemoryBarrierDevice               = 78,
		MemoryBarrierStorage              = 79,
		//MemoryBarrierSubgroup             = 80,
		MemoryBarrierTexture              = 81,
		MemoryBarrierWorkgroup            = 82,
		Min                               = 5,
		Normalize                         = 9,
		Not                               = 50,
		Pow                               = 6,
		RadToDeg                          = 36,
		Reflect                           = 8,
		Round                             = 28,
		RoundEven                         = 29,
		TextureFetch                      = 83,
		TextureQuerySize                  = 85,
		TextureQuerySizeLod               = 84,
		TextureRead                       = 2,
		TextureSampleExplicitLod          = 64,
		TextureSampleExplicitLodOffset    = 87,
		TextureSampleGrad                 = 86,
		TextureSampleGradOffset           = 88,
		TextureSampleImplicitLod          = 44,
		TextureSampleImplicitLodDepthComp = 43,
		TextureSampleImplicitLodOffset    = 89,
		TextureWrite                      = 45,
		Select                            = 47,
		Sign                              = 32,
		Sin                               = 13,
		Sinh                              = 14,
		SmoothStep                        = 53,
		Sqrt                              = 27,
		Step                              = 54,
		Tan                               = 17,
		Tanh                              = 18,
		Trunc                             = 30,
	};

	enum class LoopUnroll
	{
		Always = 0,
		Hint   = 1,
		Never  = 2
	};

	enum class MemoryLayout
	{
		Std140 = 0,
		Std430 = 1,
		Scalar = 2,
	};

	enum class ModuleFeature
	{
		Float64            = 1,
		PrimitiveExternals = 0,
		Texture1D          = 2,

		Max = Texture1D
	};

	constexpr bool EnableEnumAsNzFlags(ModuleFeature) { return true; }

	using ModuleFeatureFlags = Nz::Flags<ModuleFeature>;

	enum class NodeType
	{
		// Remember to update Max value at the end of the enum when adding an entry (next free id: 48)
		None = -1,

		// Expressions
		AccessFieldExpression        = 44,
		AccessIdentifierExpression   = 0,
		AccessIndexExpression        = 1,
		AliasValueExpression         = 2, //< note: replaced by IdentifierValueExpression
		AssignExpression             = 3,
		BinaryExpression             = 4,
		CallFunctionExpression       = 5,
		CallMethodExpression         = 6,
		CastExpression               = 7,
		ConditionalExpression        = 8,
		ConstantExpression           = 9,  //< note: replaced by IdentifierValueExpression
		ConstantArrayValueExpression = 10,
		ConstantValueExpression      = 11,
		FunctionExpression           = 12,
		IdentifierExpression         = 13,
		IdentifierValueExpression    = 46,
		IntrinsicExpression          = 14,
		IntrinsicFunctionExpression  = 15, //< note: replaced by IdentifierValueExpression
		ModuleExpression             = 42, //< note: replaced by IdentifierValueExpression
		NamedExternalBlockExpression = 43, //< note: replaced by IdentifierValueExpression
		StructTypeExpression         = 16, //< note: replaced by IdentifierValueExpression
		SwizzleExpression            = 17,
		TypeConstantExpression       = 45,
		TypeExpression               = 18, //< note: replaced by IdentifierValueExpression
		VariableValueExpression      = 19, //< note: replaced by IdentifierValueExpression
		UnaryExpression              = 20,

		// Statements
		BranchStatement                 = 21,
		BreakStatement                  = 40,
		ConditionalStatement            = 22,
		ContinueStatement               = 41,
		DeclareAliasStatement           = 23,
		DeclareConstStatement           = 24,
		DeclareExternalStatement        = 25,
		DeclareFunctionStatement        = 26,
		DeclareOptionStatement          = 27,
		DeclareStructStatement          = 28,
		DeclareVariableStatement        = 29,
		DeclareWorkgroupSharedStatement = 47,
		DiscardStatement                = 30,
		ForStatement                    = 31,
		ForEachStatement                = 32,
		ExpressionStatement             = 33,
		ImportStatement                 = 34,
		MultiStatement                  = 35,
		NoOpStatement                   = 36,
		ReturnStatement                 = 37,
		ScopedStatement                 = 38,
		WhileStatement                  = 39,

		Max = DeclareWorkgroupSharedStatement
	};

	enum class PrimitiveType
	{
		Boolean        = 0, //< bool
		Float32        = 1, //< f32
		Float64        = 5, //< f64
		Int32          = 2, //< i32
		String         = 4, //< str
		UInt32         = 3, //< u32
		FloatLiteral   = 6, //< FloatLiteral
		IntLiteral     = 7, //< IntLiteral
	};

	enum class TypeConstant
	{
		Epsilon     = 5,
		Infinity    = 0,
		Max         = 1,
		Min         = 2,
		MinPositive = 4,
		NaN         = 3
	};

	enum class UnaryType
	{
		BitwiseNot = 3, //< ~v
		LogicalNot = 0, //< !v
		Minus      = 1, //< -v
		Plus       = 2, //< +v
	};
}

#endif // NZSL_AST_ENUMS_HPP
