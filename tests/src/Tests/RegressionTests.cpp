#include <Tests/ShaderUtils.hpp>
#include <NZSL/FilesystemModuleResolver.hpp>
#include <NZSL/ShaderBuilder.hpp>
#include <NZSL/Parser.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cctype>

TEST_CASE("Regression", "[Shader]")
{
	WHEN("testing unreachable code")
	{
		// Regression test for a case where a OpReturn was wrongly emitted in a function conditionally returning a value or another
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

struct inputStruct
{
	value: f32
}

external
{
	[set(0), binding(0)] data: uniform[inputStruct]
}

fn get_value() -> f32
{
	if (data.value >= 3.0)
		return 3.0;
	else if (data.value > 2.0)
		return 2.0;
	else if (data.value > 1.0)
		return 1.0;
	else
		return 0.0;
}

[entry(frag)]
fn main()
{
	let value = get_value();
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
float get_value()
{
	if (data.value >= 3.0)
	{
		return 3.0;
	}
	else if (data.value > 2.0)
	{
		return 2.0;
	}
	else if (data.value > 1.0)
	{
		return 1.0;
	}
	else
	{
		return 0.0;
	}

}

void main()
{
	float value = get_value();
}
)");

		ExpectNZSL(*shaderModule, R"(
fn get_value() -> f32
{
	if (data.value >= 3.0)
	{
		return 3.0;
	}
	else if (data.value > 2.0)
	{
		return 2.0;
	}
	else if (data.value > 1.0)
	{
		return 1.0;
	}
	else
	{
		return 0.0;
	}

}

[entry(frag)]
fn main()
{
	let value: f32 = get_value();
}
)");

		ExpectSPIRV(*shaderModule, R"(
OpFunction
OpLabel
OpAccessChain
OpLoad
OpFOrdGreaterThanEqual
OpSelectionMerge
OpBranchConditional
OpLabel
OpReturnValue
OpLabel
OpAccessChain
OpLoad
OpFOrdGreaterThan
OpSelectionMerge
OpBranchConditional
OpLabel
OpReturnValue
OpLabel
OpAccessChain
OpLoad
OpFOrdGreaterThan
OpSelectionMerge
OpBranchConditional
OpLabel
OpReturnValue
OpLabel
OpReturnValue
OpLabel
OpBranch
OpLabel
OpBranch
OpLabel
OpUnreachable
OpFunctionEnd
OpFunction
OpLabel
OpVariable
OpFunctionCall
OpStore
OpReturn
OpFunctionEnd)");
	}

	SECTION("Matrix constructed with scalar regression test")
	{
		// Bug reported by @Kbz-8 where mat3 built with values trigger an assert and use a SPIR-V OpCompositeConstruct
		// Caused by the MatrixTransformer not applying transformation on binary operands when transforming them (causing a double transformation)
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

struct VertOut
{
	[location(0)] value: mat3[f32]
}

[entry(vert)]
fn main() -> VertOut
{
	let output: VertOut;
	output.value = mat3[f32](
		0.88655806, 0.009954549, 0.59965825,
		0.075560495, 0.29032412, 0.28093582,
		0.23636213, 0.06779966, 0.8011529
	) + mat3[f32](
		0.02265614, 0.16646017, 0.26177958,
		0.0025147542, 0.7595951, 0.8430143,
		0.7603316, 0.5172906, 0.3882018
	);
	return output;
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
void main()
{
	VertOut output_;
	output_.value = (mat3(0.886558, 0.009955, 0.599658, 0.07556, 0.290324, 0.280936, 0.236362, 0.0678, 0.801153)) + (mat3(0.022656, 0.16646, 0.26178, 0.002515, 0.759595, 0.843014, 0.760332, 0.517291, 0.388202));

	_nzslVarying0 = output_.value;
	return;

)");

		ExpectNZSL(*shaderModule, R"(
[entry(vert)]
fn main() -> VertOut
{
	let output: VertOut;
	output.value = (mat3[f32](0.88655806, 0.009954549, 0.59965825, 0.075560495, 0.29032412, 0.28093582, 0.23636213, 0.06779966, 0.8011529)) + (mat3[f32](0.02265614, 0.16646017, 0.26177958, 0.0025147542, 0.7595951, 0.8430143, 0.7603316, 0.5172906, 0.3882018));
	return output;
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeFloat 32
 %4 = OpTypeVector %3 3
 %5 = OpTypeMatrix %4 3
 %6 = OpTypePointer StorageClass(Output) %5
 %8 = OpTypeStruct %5
 %9 = OpTypePointer StorageClass(Function) %8
%10 = OpTypePointer StorageClass(Function) %5
%11 = OpTypeInt 32 0
%12 = OpConstant %11 u32(0)
%13 = OpConstant %3 f32(0.886558)
%14 = OpConstant %3 f32(0.00995455)
%15 = OpConstant %3 f32(0.599658)
%16 = OpConstant %11 u32(1)
%17 = OpConstant %3 f32(0.0755605)
%18 = OpConstant %3 f32(0.290324)
%19 = OpConstant %3 f32(0.280936)
%20 = OpConstant %11 u32(2)
%21 = OpConstant %3 f32(0.236362)
%22 = OpConstant %3 f32(0.0677997)
%23 = OpConstant %3 f32(0.801153)
%24 = OpConstant %3 f32(0.0226561)
%25 = OpConstant %3 f32(0.16646)
%26 = OpConstant %3 f32(0.26178)
%27 = OpConstant %3 f32(0.00251475)
%28 = OpConstant %3 f32(0.759595)
%29 = OpConstant %3 f32(0.843014)
%30 = OpConstant %3 f32(0.760332)
%31 = OpConstant %3 f32(0.517291)
%32 = OpConstant %3 f32(0.388202)
%33 = OpTypeInt 32 1
%34 = OpConstant %33 i32(0)
%43 = OpTypePointer StorageClass(Function) %4
 %7 = OpVariable %6 StorageClass(Output)
%35 = OpFunction %1 FunctionControl(0) %2
%36 = OpLabel
%37 = OpVariable %9 StorageClass(Function)
%38 = OpVariable %10 StorageClass(Function)
%39 = OpVariable %10 StorageClass(Function)
%40 = OpVariable %10 StorageClass(Function)
%41 = OpCompositeConstruct %4 %13 %14 %15
%42 = OpAccessChain %43 %38 %12
      OpStore %42 %41
%44 = OpCompositeConstruct %4 %17 %18 %19
%45 = OpAccessChain %43 %38 %16
      OpStore %45 %44
%46 = OpCompositeConstruct %4 %21 %22 %23
%47 = OpAccessChain %43 %38 %20
      OpStore %47 %46
%48 = OpCompositeConstruct %4 %24 %25 %26
%49 = OpAccessChain %43 %39 %12
      OpStore %49 %48
%50 = OpCompositeConstruct %4 %27 %28 %29
%51 = OpAccessChain %43 %39 %16
      OpStore %51 %50
%52 = OpCompositeConstruct %4 %30 %31 %32
%53 = OpAccessChain %43 %39 %20
      OpStore %53 %52
%54 = OpAccessChain %43 %38 %12
%55 = OpLoad %4 %54
%56 = OpAccessChain %43 %39 %12
%57 = OpLoad %4 %56
%58 = OpFAdd %4 %55 %57
%59 = OpAccessChain %43 %40 %12
      OpStore %59 %58
%60 = OpAccessChain %43 %38 %16
%61 = OpLoad %4 %60
%62 = OpAccessChain %43 %39 %16
%63 = OpLoad %4 %62
%64 = OpFAdd %4 %61 %63
%65 = OpAccessChain %43 %40 %16
      OpStore %65 %64
%66 = OpAccessChain %43 %38 %20
%67 = OpLoad %4 %66
%68 = OpAccessChain %43 %39 %20
%69 = OpLoad %4 %68
%70 = OpFAdd %4 %67 %69
%71 = OpAccessChain %43 %40 %20
      OpStore %71 %70
%72 = OpLoad %5 %40
%73 = OpAccessChain %10 %37 %34
      OpStore %73 %72
%74 = OpLoad %8 %37
%75 = OpCompositeExtract %5 %74 0
      OpStore %7 %75
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	SECTION("Calling a function as a function parameter")
	{
		// Bug found by @SirLynix where calling a function as a parameter of a function call could generate invalid SPIR-V if the first function return type didn't match the parameter type
		// This is caused by the SPIR-V previsitor and the SpirvAstVisitor not processing functions in the same order (previsitor was handling children first, ast visitor was handling children second)
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

fn Foo(v: f32) -> i32
{
	return i32(v);
}

fn Bar(v: vec2[f32]) -> f32
{
	return v.x;
}

[entry(vert)]
fn main()
{
	let x = vec2[f32](42.0, 36.0);
	let x = Foo(Bar(x));
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
int Foo(float v)
{
	return int(v);
}

float Bar(vec2 v)
{
	return v.x;
}

void main()
{
	vec2 x = vec2(42.0, 36.0);
	int x_2 = Foo(Bar(x));
}
)");

		ExpectNZSL(*shaderModule, R"(
fn Foo(v: f32) -> i32
{
	return i32(v);
}

fn Bar(v: vec2[f32]) -> f32
{
	return v.x;
}

[entry(vert)]
fn main()
{
	let x: vec2[f32] = vec2[f32](42.0, 36.0);
	let x: i32 = Foo(Bar(x));
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeInt 32 1
 %2 = OpTypeFloat 32
 %3 = OpTypePointer StorageClass(Function) %2
 %4 = OpTypeFunction %1 %3
 %5 = OpTypeVector %2 2
 %6 = OpTypePointer StorageClass(Function) %5
 %7 = OpTypeFunction %2 %6
 %8 = OpConstant %1 i32(0)
 %9 = OpTypeVoid
%10 = OpTypeFunction %9
%11 = OpConstant %2 f32(42)
%12 = OpConstant %2 f32(36)
%13 = OpTypePointer StorageClass(Function) %1
%14 = OpFunction %1 FunctionControl(0) %4
%17 = OpFunctionParameter %3
%18 = OpLabel
%19 = OpLoad %2 %17
%20 = OpConvertFToS %1 %19
      OpReturnValue %20
      OpFunctionEnd
%15 = OpFunction %2 FunctionControl(0) %7
%21 = OpFunctionParameter %6
%22 = OpLabel
%23 = OpLoad %5 %21
%24 = OpCompositeExtract %2 %23 0
      OpReturnValue %24
      OpFunctionEnd
%16 = OpFunction %9 FunctionControl(0) %10
%25 = OpLabel
%26 = OpVariable %6 StorageClass(Function)
%27 = OpVariable %6 StorageClass(Function)
%28 = OpVariable %3 StorageClass(Function)
%29 = OpVariable %13 StorageClass(Function)
%30 = OpCompositeConstruct %5 %11 %12
      OpStore %26 %30
%31 = OpLoad %5 %26
      OpStore %27 %31
%32 = OpFunctionCall %2 %15 %27
      OpStore %28 %32
%33 = OpFunctionCall %1 %14 %28
      OpStore %29 %33
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	SECTION("Array of matN[FloatLiteral] are not resolved")
	{
		// Bug found by @SirLynix where arrays of matrices using float literals are not resolved to f32
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

[entry(vert)]
fn main()
{
	let faceIndex = 3;

	let projMatrix = mat4(
		1.0, 0.0, 0.0, 0.0,
		0.0, -1.0, 0.0, 0.0,
		0.0, 0.0, -1.0001, -1.0,
		0.0, 0.0, -0.010001, 0.0
	);

	let viewMatrices = array(
		mat4(
			0.0, 0.0, -1.0, 0.0,
			0.0, 1.0, 0.0, 0.0,
			1.0, 0.0, 0.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		),
		mat4(
			0.0, 0.0, 1.0, 0.0,
			0.0, 1.0, 0.0, 0.0,
			-1.0, 0.0, 0.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		),
		mat4(
			1.0, 0.0, 0.0, 0.0,
			0.0, 0.0, -1.0, 0.0,
			0.0, 1.0, 0.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		),
		mat4(
			1.0, 0.0, 0.0, 0.0,
			0.0, 0.0, 1.0, 0.0,
			0.0, -1.0, 0.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		),
		mat4(
			1.0, 0.0, 0.0, 0.0,
			0.0, 1.0, 0.0, 0.0,
			0.0, 0.0, 1.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		),
		mat4(
			-1.0, 0.0, 0.0, 0.0,
			0.0, 1.0, 0.0, 0.0,
			0.0, 0.0, -1.0, 0.0,
			0.0, 0.0, 0.0, 1.0
		)
	);

	let viewProj = projMatrix * viewMatrices[faceIndex];
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
void main()
{
	int faceIndex = 3;
	mat4 projMatrix = mat4(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, -1.0001, -1.0, 0.0, 0.0, -0.010001, 0.0);
	mat4 viewMatrices[6] = mat4[6](mat4(0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 1.0));
	mat4 viewProj = projMatrix * viewMatrices[faceIndex];
}
)");

		ExpectNZSL(*shaderModule, R"(
[entry(vert)]
fn main()
{
	let faceIndex: i32 = 3;
	let projMatrix: mat4[f32] = mat4(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, -1.0001, -1.0, 0.0, 0.0, -0.010001, 0.0);
	let viewMatrices: array[mat4[f32], 6] = array(mat4(0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0), mat4(-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 1.0));
	let viewProj: mat4[f32] = projMatrix * viewMatrices[faceIndex];
)");

		ExpectSPIRV(*shaderModule, R"(
  %1 = OpTypeVoid
  %2 = OpTypeFunction %1
  %3 = OpTypeInt 32 1
  %4 = OpConstant %3 i32(3)
  %5 = OpTypePointer StorageClass(Function) %3
  %6 = OpTypeFloat 32
  %7 = OpTypeVector %6 4
  %8 = OpTypeMatrix %7 4
  %9 = OpTypePointer StorageClass(Function) %8
 %10 = OpTypeInt 32 0
 %11 = OpConstant %10 u32(0)
 %12 = OpConstant %6 f32(1)
 %13 = OpConstant %6 f32(0)
 %14 = OpConstant %10 u32(1)
 %15 = OpConstant %6 f32(-1)
 %16 = OpConstant %10 u32(2)
 %17 = OpConstant %6 f32(-1.0001)
 %18 = OpConstant %10 u32(3)
 %19 = OpConstant %6 f32(-0.010001)
 %20 = OpConstant %10 u32(6)
 %21 = OpTypeArray %8 %20
 %22 = OpTypePointer StorageClass(Function) %21
 %38 = OpTypePointer StorageClass(Function) %7
 %23 = OpFunction %1 FunctionControl(0) %2
 %24 = OpLabel
 %25 = OpVariable %5 StorageClass(Function)
 %26 = OpVariable %9 StorageClass(Function)
 %27 = OpVariable %9 StorageClass(Function)
 %28 = OpVariable %9 StorageClass(Function)
 %29 = OpVariable %9 StorageClass(Function)
 %30 = OpVariable %9 StorageClass(Function)
 %31 = OpVariable %9 StorageClass(Function)
 %32 = OpVariable %9 StorageClass(Function)
 %33 = OpVariable %9 StorageClass(Function)
 %34 = OpVariable %22 StorageClass(Function)
 %35 = OpVariable %9 StorageClass(Function)
       OpStore %25 %4
 %36 = OpCompositeConstruct %7 %12 %13 %13 %13
 %37 = OpAccessChain %38 %26 %11
       OpStore %37 %36
 %39 = OpCompositeConstruct %7 %13 %15 %13 %13
 %40 = OpAccessChain %38 %26 %14
       OpStore %40 %39
 %41 = OpCompositeConstruct %7 %13 %13 %17 %15
 %42 = OpAccessChain %38 %26 %16
       OpStore %42 %41
 %43 = OpCompositeConstruct %7 %13 %13 %19 %13
 %44 = OpAccessChain %38 %26 %18
       OpStore %44 %43
 %45 = OpLoad %8 %26
       OpStore %27 %45
 %46 = OpCompositeConstruct %7 %13 %13 %15 %13
 %47 = OpAccessChain %38 %28 %11
       OpStore %47 %46
 %48 = OpCompositeConstruct %7 %13 %12 %13 %13
 %49 = OpAccessChain %38 %28 %14
       OpStore %49 %48
 %50 = OpCompositeConstruct %7 %12 %13 %13 %13
 %51 = OpAccessChain %38 %28 %16
       OpStore %51 %50
 %52 = OpCompositeConstruct %7 %13 %13 %13 %12
 %53 = OpAccessChain %38 %28 %18
       OpStore %53 %52
 %54 = OpCompositeConstruct %7 %13 %13 %12 %13
 %55 = OpAccessChain %38 %29 %11
       OpStore %55 %54
 %56 = OpCompositeConstruct %7 %13 %12 %13 %13
 %57 = OpAccessChain %38 %29 %14
       OpStore %57 %56
 %58 = OpCompositeConstruct %7 %15 %13 %13 %13
 %59 = OpAccessChain %38 %29 %16
       OpStore %59 %58
 %60 = OpCompositeConstruct %7 %13 %13 %13 %12
 %61 = OpAccessChain %38 %29 %18
       OpStore %61 %60
 %62 = OpCompositeConstruct %7 %12 %13 %13 %13
 %63 = OpAccessChain %38 %30 %11
       OpStore %63 %62
 %64 = OpCompositeConstruct %7 %13 %13 %15 %13
 %65 = OpAccessChain %38 %30 %14
       OpStore %65 %64
 %66 = OpCompositeConstruct %7 %13 %12 %13 %13
 %67 = OpAccessChain %38 %30 %16
       OpStore %67 %66
 %68 = OpCompositeConstruct %7 %13 %13 %13 %12
 %69 = OpAccessChain %38 %30 %18
       OpStore %69 %68
 %70 = OpCompositeConstruct %7 %12 %13 %13 %13
 %71 = OpAccessChain %38 %31 %11
       OpStore %71 %70
 %72 = OpCompositeConstruct %7 %13 %13 %12 %13
 %73 = OpAccessChain %38 %31 %14
       OpStore %73 %72
 %74 = OpCompositeConstruct %7 %13 %15 %13 %13
 %75 = OpAccessChain %38 %31 %16
       OpStore %75 %74
 %76 = OpCompositeConstruct %7 %13 %13 %13 %12
 %77 = OpAccessChain %38 %31 %18
       OpStore %77 %76
 %78 = OpCompositeConstruct %7 %12 %13 %13 %13
 %79 = OpAccessChain %38 %32 %11
       OpStore %79 %78
 %80 = OpCompositeConstruct %7 %13 %12 %13 %13
 %81 = OpAccessChain %38 %32 %14
       OpStore %81 %80
 %82 = OpCompositeConstruct %7 %13 %13 %12 %13
 %83 = OpAccessChain %38 %32 %16
       OpStore %83 %82
 %84 = OpCompositeConstruct %7 %13 %13 %13 %12
 %85 = OpAccessChain %38 %32 %18
       OpStore %85 %84
 %86 = OpCompositeConstruct %7 %15 %13 %13 %13
 %87 = OpAccessChain %38 %33 %11
       OpStore %87 %86
 %88 = OpCompositeConstruct %7 %13 %12 %13 %13
 %89 = OpAccessChain %38 %33 %14
       OpStore %89 %88
 %90 = OpCompositeConstruct %7 %13 %13 %15 %13
 %91 = OpAccessChain %38 %33 %16
       OpStore %91 %90
 %92 = OpCompositeConstruct %7 %13 %13 %13 %12
 %93 = OpAccessChain %38 %33 %18
       OpStore %93 %92
 %94 = OpLoad %8 %28
 %95 = OpLoad %8 %29
 %96 = OpLoad %8 %30
 %97 = OpLoad %8 %31
 %98 = OpLoad %8 %32
 %99 = OpLoad %8 %33
%100 = OpCompositeConstruct %21 %94 %95 %96 %97 %98 %99
       OpStore %34 %100
%101 = OpLoad %8 %27
%102 = OpLoad %3 %25
%103 = OpAccessChain %9 %34 %102
%104 = OpLoad %8 %103
%105 = OpMatrixTimesMatrix %8 %101 %104
       OpStore %35 %105
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}

	SECTION("Array of alias")
	{
		// Bug found by @SirLynix where arrays of aliases (e.g. imported struct from another module) were not resolved properly
		std::string_view nzslSource = R"(
[nzsl("1.2")]
module;

struct Foo {}
alias Bar = Foo;

struct Baz
{
	foo: array[Bar, 8]
}

[entry(frag)]
fn main()
{
	let baz: Baz;
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
struct Foo
{
	int dummy;

};

struct Baz
{
	Foo foo[8];
};

void main()
{
	Baz baz;
}
)");

		ExpectSPIRV(*shaderModule, R"(
      OpCapability Capability(Shader)
      OpMemoryModel AddressingModel(Logical) MemoryModel(GLSL450)
      OpEntryPoint ExecutionModel(Fragment) %9 "main"
      OpExecutionMode %9 ExecutionMode(OriginUpperLeft)
      OpSource SourceLanguage(NZSL) 4202496
      OpSourceExtension "Version: 1.2"
      OpName %3 "Foo"
      OpName %7 "Baz"
      OpMemberName %7 0 "foo"
      OpName %9 "main"
      OpMemberDecorate %7 0 Decoration(Offset) 0
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeStruct
 %4 = OpTypeInt 32 0
 %5 = OpConstant %4 u32(8)
 %6 = OpTypeArray %3 %5
 %7 = OpTypeStruct %6
 %8 = OpTypePointer StorageClass(Function) %7
 %9 = OpFunction %1 FunctionControl(0) %2
%10 = OpLabel
%11 = OpVariable %8 StorageClass(Function)
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	SECTION("Remapping indices bug")
	{
		// Bug found by @SirLynix when importing a precompiled module containing a function calling a function declared later
		// This happened because the IndexRemapperTransformed didn't process function statements in a second pass
		std::string_view moduleSource = R"(
[nzsl("1.2")]
module Imported;

[export]
fn foo() -> vec3[f32]
{
	return bar().xxx;
}

fn bar() -> f32
{
	return 42.0;
}
)";

		nzsl::Ast::ResolveTransformer transformer;

		nzsl::Ast::ModulePtr importedModule = nzsl::Parse(moduleSource);
		{
			nzsl::Ast::TransformerContext context;
			context.partialCompilation = true;

			transformer.Transform(*importedModule, context);
		}

		std::string_view nzslSource = R"(
[nzsl("1.2")]
module;

import Imported;

[entry(frag)]
fn main()
{
	Imported.foo();
}

fn baz() -> vec3[f32]
{
	// Will be called instead of bar
	return (42.0).xxx;
}
)";

		auto moduleResolver = std::make_shared<nzsl::FilesystemModuleResolver>();
		moduleResolver->RegisterModule(importedModule);

		nzsl::Ast::ResolveTransformer::Options resolverOptions;
		resolverOptions.moduleResolver = moduleResolver;

		ResolveOptions resolveOptions;
		resolveOptions.identifierResolverOptions = &resolverOptions;

		nzsl::Ast::ModulePtr nzslModule = nzsl::Parse(nzslSource);
		{
			nzsl::Ast::TransformerContext context;
			context.partialCompilation = true;

			transformer.Transform(*nzslModule, context);
		}

		ResolveModule(*nzslModule, resolveOptions);
	}

	SECTION("Wrong SPIR-V generation")
	{
		// Continuation of "Calling a function as a function parameter" in some other cases
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

[tag("Material")]
[set(2), auto_binding]
external Material
{
	[tag("BlockTexture1")] texture1: sampler2D_array[f32],
}

fn SampleBlockGrad(uv: vec2[f32], texIndices: vec2[i32], dx: vec2[f32], dy: vec2[f32]) -> vec4[f32]
{
	/* abreged */
	return Material.texture1.SampleGrad(vec3[f32](uv, f32(texIndices.y)), dx, dy);
}

fn bar( p: vec2[f32] ) -> vec2[f32]
{
	return fract( sin( mat2( vec2( 127.1, 311.7 ), vec2( 269.5, 183.3 ) ) * p ) * 43758.5453 );
}

fn foo(uv: vec2[f32], texIndices: vec2[i32]) -> vec4[f32]
{
	let skewV = uv; /* abreged */
	let bwVx: mat4[f32]; /* abreged */

	let ddxUV = ddx(uv);
	let ddyUV = ddy(uv);

	return SampleBlockGrad(uv + bar(bwVx[0].xy), texIndices, ddxUV, ddyUV) * bwVx[3].x;
}

[entry(frag)]
fn main()
{
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeFloat 32
 %2 = OpTypeImage %1 Dim(Dim2D) 0 1 0 1 ImageFormat(Unknown)
 %3 = OpTypeSampledImage %2
 %4 = OpTypePointer StorageClass(UniformConstant) %3
 %6 = OpTypeVector %1 4
 %7 = OpTypeVector %1 2
 %8 = OpTypePointer StorageClass(Function) %7
 %9 = OpTypeInt 32 1
%10 = OpTypeVector %9 2
%11 = OpTypePointer StorageClass(Function) %10
%12 = OpTypeFunction %6 %8 %11 %8 %8
%13 = OpConstant %9 i32(1)
%14 = OpTypeVector %1 3
%15 = OpTypeFunction %7 %8
%16 = OpTypeMatrix %7 2
%17 = OpTypePointer StorageClass(Function) %16
%18 = OpTypeInt 32 0
%19 = OpConstant %18 u32(0)
%20 = OpConstant %1 f32(127.1)
%21 = OpConstant %1 f32(311.7)
%22 = OpConstantComposite %7 %20 %21
%23 = OpConstant %18 u32(1)
%24 = OpConstant %1 f32(269.5)
%25 = OpConstant %1 f32(183.3)
%26 = OpConstantComposite %7 %24 %25
%27 = OpConstant %1 f32(43758.5)
%28 = OpTypeFunction %6 %8 %11
%29 = OpTypeMatrix %6 4
%30 = OpTypePointer StorageClass(Function) %29
%31 = OpConstant %9 i32(0)
%32 = OpConstant %9 i32(3)
%33 = OpTypeVoid
%34 = OpTypeFunction %33
%83 = OpTypePointer StorageClass(Function) %6
 %5 = OpVariable %4 StorageClass(UniformConstant)
%36 = OpFunction %6 FunctionControl(0) %12
%40 = OpFunctionParameter %8
%41 = OpFunctionParameter %11
%42 = OpFunctionParameter %8
%43 = OpFunctionParameter %8
%44 = OpLabel
%45 = OpLoad %3 %5
%46 = OpLoad %7 %40
%47 = OpLoad %10 %41
%48 = OpCompositeExtract %9 %47 1
%49 = OpConvertSToF %1 %48
%50 = OpCompositeConstruct %14 %46 %49
%51 = OpLoad %7 %42
%52 = OpLoad %7 %43
%53 = OpImageSampleExplicitLod %6 %45 %50 ImageOperands(4) ImageOperands(51) ImageOperands(52)
      OpReturnValue %53
      OpFunctionEnd
%37 = OpFunction %7 FunctionControl(0) %15
%54 = OpFunctionParameter %8
%55 = OpLabel
%56 = OpVariable %17 StorageClass(Function)
%57 = OpAccessChain %8 %56 %19
      OpStore %57 %22
%58 = OpAccessChain %8 %56 %23
      OpStore %58 %26
%59 = OpLoad %16 %56
%60 = OpLoad %7 %54
%61 = OpMatrixTimesVector %7 %59 %60
%62 = OpExtInst %7 GLSLstd450 Sin %61
%63 = OpVectorTimesScalar %7 %62 %27
%64 = OpExtInst %7 GLSLstd450 Fract %63
      OpReturnValue %64
      OpFunctionEnd
%38 = OpFunction %6 FunctionControl(0) %28
%65 = OpFunctionParameter %8
%66 = OpFunctionParameter %11
%67 = OpLabel
%68 = OpVariable %8 StorageClass(Function)
%69 = OpVariable %30 StorageClass(Function)
%70 = OpVariable %8 StorageClass(Function)
%71 = OpVariable %8 StorageClass(Function)
%72 = OpVariable %8 StorageClass(Function)
%73 = OpVariable %8 StorageClass(Function)
%74 = OpVariable %11 StorageClass(Function)
%75 = OpVariable %8 StorageClass(Function)
%76 = OpVariable %8 StorageClass(Function)
%77 = OpLoad %7 %65
      OpStore %68 %77
%78 = OpLoad %7 %65
%79 = OpDPdx %7 %78
      OpStore %70 %79
%80 = OpLoad %7 %65
%81 = OpDPdy %7 %80
      OpStore %71 %81
%82 = OpLoad %7 %65
%84 = OpAccessChain %83 %69 %31
%85 = OpLoad %6 %84
%86 = OpVectorShuffle %7 %85 %85 0 1
      OpStore %72 %86
%87 = OpFunctionCall %7 %37 %72
%88 = OpFAdd %7 %82 %87
%89 = OpLoad %10 %66
%90 = OpLoad %7 %70
%91 = OpLoad %7 %71
      OpStore %73 %88
      OpStore %74 %89
      OpStore %75 %90
      OpStore %76 %91
%92 = OpFunctionCall %6 %36 %73 %74 %75 %76
%93 = OpAccessChain %83 %69 %32
%94 = OpLoad %6 %93
%95 = OpCompositeExtract %1 %94 0
%96 = OpVectorTimesScalar %6 %92 %95
      OpReturnValue %96
      OpFunctionEnd
%39 = OpFunction %33 FunctionControl(0) %34
%97 = OpLabel
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

}
