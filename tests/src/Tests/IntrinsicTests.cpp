#include <Tests/ShaderUtils.hpp>
#include <NZSL/ShaderBuilder.hpp>
#include <NZSL/Parser.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cctype>

TEST_CASE("intrinsics", "[Shader]")
{
	WHEN("testing general intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

[layout(std140)]
struct DataStruct
{
	values: dyn_array[i32]
}

external
{
	[binding(0)] data: storage[DataStruct]
}

[entry(frag)]
fn main()
{
	let a = array[f32](1.0, 2.0, 3.0);

	let arraySize = a.Size();
	let dynArraySize = data.values.Size();
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// SSBO requires GLSL 4.3O
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 3;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
// struct DataStruct omitted (used as UBO/SSBO)

layout(std140) buffer _nzslBindingdata
{
	int values[];
} data;

void main()
{
	float a[3] = float[3](1.0, 2.0, 3.0);
	uint arraySize = uint(a.length());
	uint dynArraySize = uint(data.values.length());
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
[layout(std140)]
struct DataStruct
{
	values: dyn_array[i32]
}

external
{
	[set(0), binding(0)] data: storage[DataStruct]
}

[entry(frag)]
fn main()
{
	let a: array[f32, 3] = array[f32, 3](1.0, 2.0, 3.0);
	let arraySize: u32 = a.Size();
	let dynArraySize: u32 = data.values.Size();
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeInt 32 1
 %2 = OpTypeRuntimeArray %1
 %3 = OpTypeStruct %2
 %4 = OpTypePointer StorageClass(Uniform) %3
 %6 = OpTypeVoid
 %7 = OpTypeFunction %6
 %8 = OpTypeFloat 32
 %9 = OpConstant %8 f32(1)
%10 = OpConstant %8 f32(2)
%11 = OpConstant %8 f32(3)
%12 = OpTypeInt 32 0
%13 = OpConstant %12 u32(3)
%14 = OpTypeArray %8 %13
%15 = OpTypePointer StorageClass(Function) %14
%16 = OpTypePointer StorageClass(Function) %12
%17 = OpConstant %1 i32(0)
%18 = OpTypeRuntimeArray %1
 %5 = OpVariable %4 StorageClass(Uniform)
%19 = OpFunction %6 FunctionControl(0) %7
%20 = OpLabel
%21 = OpVariable %15 StorageClass(Function)
%22 = OpVariable %16 StorageClass(Function)
%23 = OpVariable %16 StorageClass(Function)
%24 = OpCompositeConstruct %14 %9 %10 %11
      OpStore %21 %24
      OpStore %22 %13
%25 = OpArrayLength %12 %5 0
      OpStore %23 %25
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing texture intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(texture1D)]
module;

[auto_binding]
external
{
	tex1D: sampler1D[f32],
	tex1DArray: sampler1D_array[f32],
	tex2D: sampler2D[f32],
	tex2DArray: sampler2D_array[f32],
	tex3D: sampler3D[f32],
	texCube: sampler_cube[f32],
	tex1DDepth: depth_sampler1D[f32],
	tex1DArrayDepth: depth_sampler1D_array[f32],
	tex2DDepth: depth_sampler2D[f32],
	tex2DArrayDepth: depth_sampler2D_array[f32],
	texCubeDepth: depth_sampler_cube[f32],
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let depth = 0.5;
	let uv1f = input.uv.x;
	let uv2f = input.uv.xy;
	let uv3f = input.uv.xyz;

	let sampleResult1 = tex1D.Sample(uv1f);
	let sampleResult2 = tex1DArray.Sample(uv2f);
	let sampleResult3 = tex2D.Sample(uv2f);
	let sampleResult4 = tex2DArray.Sample(uv3f);
	let sampleResult5 = tex3D.Sample(uv3f);
	let sampleResult6 = texCube.Sample(uv3f);

	let depthSampleResult1 = tex1DDepth.SampleDepthComp(uv1f, depth);
	let depthSampleResult2 = tex1DArrayDepth.SampleDepthComp(uv2f, depth);
	let depthSampleResult3 = tex2DDepth.SampleDepthComp(uv2f, depth);
	let depthSampleResult4 = tex2DArrayDepth.SampleDepthComp(uv3f, depth);
	let depthSampleResult5 = texCubeDepth.SampleDepthComp(uv3f, depth);

	let sampleGradResult1 = tex1D.SampleGrad(uv1f, ddx(uv1f), ddy(uv1f));
	let sampleGradResult2 = tex1DArray.SampleGrad(uv2f, ddx(uv1f), ddy(uv1f));
	let sampleGradResult3 = tex2D.SampleGrad(uv2f, ddx(uv2f), ddy(uv2f));
	let sampleGradResult4 = tex2DArray.SampleGrad(uv3f, ddx(uv2f), ddy(uv2f));
	let sampleGradResult5 = tex3D.SampleGrad(uv3f, ddx(uv3f), ddy(uv3f));
	let sampleGradResult6 = texCube.SampleGrad(uv3f, ddx(uv3f), ddy(uv3f));
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// sampler1D and sampler1D_array are not supported by GLSL ES
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glES = false;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 6;

		nzsl::GlslWriter::Parameters glslParameters;
		for (unsigned int i = 0; i < 11; ++i)
			glslParameters.bindingMapping.emplace(i, 10 - i);

		ExpectGLSL(*shaderModule, R"(
layout(binding = 10) uniform sampler1D tex1D;
layout(binding = 9) uniform sampler1DArray tex1DArray;
layout(binding = 8) uniform sampler2D tex2D;
layout(binding = 7) uniform sampler2DArray tex2DArray;
layout(binding = 6) uniform sampler3D tex3D;
layout(binding = 5) uniform samplerCube texCube;
layout(binding = 4) uniform sampler1DShadow tex1DDepth;
layout(binding = 3) uniform sampler1DArrayShadow tex1DArrayDepth;
layout(binding = 2) uniform sampler2DShadow tex2DDepth;
layout(binding = 1) uniform sampler2DArrayShadow tex2DArrayDepth;
layout(binding = 0) uniform samplerCubeShadow texCubeDepth;

struct VertOutput
{
	vec3 uv;
};

/**************** Inputs ****************/
layout(location = 0) in vec3 _nzslInuv;

void main()
{
	VertOutput input_;
	input_.uv = _nzslInuv;

	float depth = 0.5;
	float uv1f = input_.uv.x;
	vec2 uv2f = input_.uv.xy;
	vec3 uv3f = input_.uv.xyz;
	vec4 sampleResult1 = texture(tex1D, uv1f);
	vec4 sampleResult2 = texture(tex1DArray, uv2f);
	vec4 sampleResult3 = texture(tex2D, uv2f);
	vec4 sampleResult4 = texture(tex2DArray, uv3f);
	vec4 sampleResult5 = texture(tex3D, uv3f);
	vec4 sampleResult6 = texture(texCube, uv3f);
	float depthSampleResult1 = texture(tex1DDepth, vec3(uv1f, 0.0, depth));
	float depthSampleResult2 = texture(tex1DArrayDepth, vec3(uv2f, depth));
	float depthSampleResult3 = texture(tex2DDepth, vec3(uv2f, depth));
	float depthSampleResult4 = texture(tex2DArrayDepth, vec4(uv3f, depth));
	float depthSampleResult5 = texture(texCubeDepth, vec4(uv3f, depth));
	vec4 sampleGradResult1 = textureGrad(tex1D, uv1f, dFdx(uv1f), dFdy(uv1f));
	vec4 sampleGradResult2 = textureGrad(tex1DArray, uv2f, dFdx(uv1f), dFdy(uv1f));
	vec4 sampleGradResult3 = textureGrad(tex2D, uv2f, dFdx(uv2f), dFdy(uv2f));
	vec4 sampleGradResult4 = textureGrad(tex2DArray, uv3f, dFdx(uv2f), dFdy(uv2f));
	vec4 sampleGradResult5 = textureGrad(tex3D, uv3f, dFdx(uv3f), dFdy(uv3f));
	vec4 sampleGradResult6 = textureGrad(texCube, uv3f, dFdx(uv3f), dFdy(uv3f));
}
)", {}, glslEnv, true, glslParameters);

		ExpectNZSL(*shaderModule, R"(
[auto_binding(true)]
external
{
	[set(0), binding(0)] tex1D: sampler1D[f32],
	[set(0), binding(1)] tex1DArray: sampler1D_array[f32],
	[set(0), binding(2)] tex2D: sampler2D[f32],
	[set(0), binding(3)] tex2DArray: sampler2D_array[f32],
	[set(0), binding(4)] tex3D: sampler3D[f32],
	[set(0), binding(5)] texCube: sampler_cube[f32],
	[set(0), binding(6)] tex1DDepth: depth_sampler1D[f32],
	[set(0), binding(7)] tex1DArrayDepth: depth_sampler1D_array[f32],
	[set(0), binding(8)] tex2DDepth: depth_sampler2D[f32],
	[set(0), binding(9)] tex2DArrayDepth: depth_sampler2D_array[f32],
	[set(0), binding(10)] texCubeDepth: depth_sampler_cube[f32]
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let depth: f32 = 0.5;
	let uv1f: f32 = input.uv.x;
	let uv2f: vec2[f32] = input.uv.xy;
	let uv3f: vec3[f32] = input.uv.xyz;
	let sampleResult1: vec4[f32] = tex1D.Sample(uv1f);
	let sampleResult2: vec4[f32] = tex1DArray.Sample(uv2f);
	let sampleResult3: vec4[f32] = tex2D.Sample(uv2f);
	let sampleResult4: vec4[f32] = tex2DArray.Sample(uv3f);
	let sampleResult5: vec4[f32] = tex3D.Sample(uv3f);
	let sampleResult6: vec4[f32] = texCube.Sample(uv3f);
	let depthSampleResult1: f32 = tex1DDepth.SampleDepthComp(uv1f, depth);
	let depthSampleResult2: f32 = tex1DArrayDepth.SampleDepthComp(uv2f, depth);
	let depthSampleResult3: f32 = tex2DDepth.SampleDepthComp(uv2f, depth);
	let depthSampleResult4: f32 = tex2DArrayDepth.SampleDepthComp(uv3f, depth);
	let depthSampleResult5: f32 = texCubeDepth.SampleDepthComp(uv3f, depth);
	let sampleGradResult1: vec4[f32] = tex1D.SampleGrad(uv1f, ddx(uv1f), ddy(uv1f));
	let sampleGradResult2: vec4[f32] = tex1DArray.SampleGrad(uv2f, ddx(uv1f), ddy(uv1f));
	let sampleGradResult3: vec4[f32] = tex2D.SampleGrad(uv2f, ddx(uv2f), ddy(uv2f));
	let sampleGradResult4: vec4[f32] = tex2DArray.SampleGrad(uv3f, ddx(uv2f), ddy(uv2f));
	let sampleGradResult5: vec4[f32] = tex3D.SampleGrad(uv3f, ddx(uv3f), ddy(uv3f));
	let sampleGradResult6: vec4[f32] = texCube.SampleGrad(uv3f, ddx(uv3f), ddy(uv3f));
}
)");

		ExpectSPIRV(*shaderModule, R"(
       OpCapability Capability(Shader)
       OpCapability Capability(Sampled1D)
       OpMemoryModel AddressingModel(Logical) MemoryModel(GLSL450)
       OpEntryPoint ExecutionModel(Fragment) %64 "main" %50
       OpExecutionMode %64 ExecutionMode(OriginUpperLeft)
       OpSource SourceLanguage(NZSL) 4198400
       OpSourceExtension "Version: 1.1"
       OpName %54 "VertOutput"
       OpMemberName %54 0 "uv"
       OpName %5 "tex1D"
       OpName %9 "tex1DArray"
       OpName %13 "tex2D"
       OpName %17 "tex2DArray"
       OpName %21 "tex3D"
       OpName %25 "texCube"
       OpName %29 "tex1DDepth"
       OpName %33 "tex1DArrayDepth"
       OpName %37 "tex2DDepth"
       OpName %41 "tex2DArrayDepth"
       OpName %45 "texCubeDepth"
       OpName %50 "uv"
       OpName %64 "main"
       OpDecorate %5 Decoration(Binding) 0
       OpDecorate %5 Decoration(DescriptorSet) 0
       OpDecorate %9 Decoration(Binding) 1
       OpDecorate %9 Decoration(DescriptorSet) 0
       OpDecorate %13 Decoration(Binding) 2
       OpDecorate %13 Decoration(DescriptorSet) 0
       OpDecorate %17 Decoration(Binding) 3
       OpDecorate %17 Decoration(DescriptorSet) 0
       OpDecorate %21 Decoration(Binding) 4
       OpDecorate %21 Decoration(DescriptorSet) 0
       OpDecorate %25 Decoration(Binding) 5
       OpDecorate %25 Decoration(DescriptorSet) 0
       OpDecorate %29 Decoration(Binding) 6
       OpDecorate %29 Decoration(DescriptorSet) 0
       OpDecorate %33 Decoration(Binding) 7
       OpDecorate %33 Decoration(DescriptorSet) 0
       OpDecorate %37 Decoration(Binding) 8
       OpDecorate %37 Decoration(DescriptorSet) 0
       OpDecorate %41 Decoration(Binding) 9
       OpDecorate %41 Decoration(DescriptorSet) 0
       OpDecorate %45 Decoration(Binding) 10
       OpDecorate %45 Decoration(DescriptorSet) 0
       OpDecorate %50 Decoration(Location) 0
       OpMemberDecorate %54 0 Decoration(Offset) 0
  %1 = OpTypeFloat 32
  %2 = OpTypeImage %1 Dim(Dim1D) 0 0 0 1 ImageFormat(Unknown)
  %3 = OpTypeSampledImage %2
  %4 = OpTypePointer StorageClass(UniformConstant) %3
  %6 = OpTypeImage %1 Dim(Dim1D) 0 1 0 1 ImageFormat(Unknown)
  %7 = OpTypeSampledImage %6
  %8 = OpTypePointer StorageClass(UniformConstant) %7
 %10 = OpTypeImage %1 Dim(Dim2D) 0 0 0 1 ImageFormat(Unknown)
 %11 = OpTypeSampledImage %10
 %12 = OpTypePointer StorageClass(UniformConstant) %11
 %14 = OpTypeImage %1 Dim(Dim2D) 0 1 0 1 ImageFormat(Unknown)
 %15 = OpTypeSampledImage %14
 %16 = OpTypePointer StorageClass(UniformConstant) %15
 %18 = OpTypeImage %1 Dim(Dim3D) 0 0 0 1 ImageFormat(Unknown)
 %19 = OpTypeSampledImage %18
 %20 = OpTypePointer StorageClass(UniformConstant) %19
 %22 = OpTypeImage %1 Dim(Cube) 0 0 0 1 ImageFormat(Unknown)
 %23 = OpTypeSampledImage %22
 %24 = OpTypePointer StorageClass(UniformConstant) %23
 %26 = OpTypeImage %1 Dim(Dim1D) 1 0 0 1 ImageFormat(Unknown)
 %27 = OpTypeSampledImage %26
 %28 = OpTypePointer StorageClass(UniformConstant) %27
 %30 = OpTypeImage %1 Dim(Dim1D) 1 1 0 1 ImageFormat(Unknown)
 %31 = OpTypeSampledImage %30
 %32 = OpTypePointer StorageClass(UniformConstant) %31
 %34 = OpTypeImage %1 Dim(Dim2D) 1 0 0 1 ImageFormat(Unknown)
 %35 = OpTypeSampledImage %34
 %36 = OpTypePointer StorageClass(UniformConstant) %35
 %38 = OpTypeImage %1 Dim(Dim2D) 1 1 0 1 ImageFormat(Unknown)
 %39 = OpTypeSampledImage %38
 %40 = OpTypePointer StorageClass(UniformConstant) %39
 %42 = OpTypeImage %1 Dim(Cube) 1 0 0 1 ImageFormat(Unknown)
 %43 = OpTypeSampledImage %42
 %44 = OpTypePointer StorageClass(UniformConstant) %43
 %46 = OpTypeVoid
 %47 = OpTypeFunction %46
 %48 = OpTypeVector %1 3
 %49 = OpTypePointer StorageClass(Input) %48
 %51 = OpTypeInt 32 1
 %52 = OpConstant %51 i32(0)
 %53 = OpTypePointer StorageClass(Function) %48
 %54 = OpTypeStruct %48
 %55 = OpTypePointer StorageClass(Function) %54
 %56 = OpConstant %1 f32(0.5)
 %57 = OpTypePointer StorageClass(Function) %1
 %58 = OpConstant %51 i32(1)
 %59 = OpTypeVector %1 2
 %60 = OpTypePointer StorageClass(Function) %59
 %61 = OpConstant %51 i32(2)
 %62 = OpTypeVector %1 4
 %63 = OpTypePointer StorageClass(Function) %62
  %5 = OpVariable %4 StorageClass(UniformConstant)
  %9 = OpVariable %8 StorageClass(UniformConstant)
 %13 = OpVariable %12 StorageClass(UniformConstant)
 %17 = OpVariable %16 StorageClass(UniformConstant)
 %21 = OpVariable %20 StorageClass(UniformConstant)
 %25 = OpVariable %24 StorageClass(UniformConstant)
 %29 = OpVariable %28 StorageClass(UniformConstant)
 %33 = OpVariable %32 StorageClass(UniformConstant)
 %37 = OpVariable %36 StorageClass(UniformConstant)
 %41 = OpVariable %40 StorageClass(UniformConstant)
 %45 = OpVariable %44 StorageClass(UniformConstant)
 %50 = OpVariable %49 StorageClass(Input)
 %64 = OpFunction %46 FunctionControl(0) %47
 %65 = OpLabel
 %66 = OpVariable %57 StorageClass(Function)
 %67 = OpVariable %57 StorageClass(Function)
 %68 = OpVariable %60 StorageClass(Function)
 %69 = OpVariable %53 StorageClass(Function)
 %70 = OpVariable %63 StorageClass(Function)
 %71 = OpVariable %63 StorageClass(Function)
 %72 = OpVariable %63 StorageClass(Function)
 %73 = OpVariable %63 StorageClass(Function)
 %74 = OpVariable %63 StorageClass(Function)
 %75 = OpVariable %63 StorageClass(Function)
 %76 = OpVariable %57 StorageClass(Function)
 %77 = OpVariable %57 StorageClass(Function)
 %78 = OpVariable %57 StorageClass(Function)
 %79 = OpVariable %57 StorageClass(Function)
 %80 = OpVariable %57 StorageClass(Function)
 %81 = OpVariable %63 StorageClass(Function)
 %82 = OpVariable %63 StorageClass(Function)
 %83 = OpVariable %63 StorageClass(Function)
 %84 = OpVariable %63 StorageClass(Function)
 %85 = OpVariable %63 StorageClass(Function)
 %86 = OpVariable %63 StorageClass(Function)
 %87 = OpVariable %55 StorageClass(Function)
 %88 = OpAccessChain %53 %87 %52
       OpCopyMemory %88 %50
       OpStore %66 %56
 %89 = OpAccessChain %53 %87 %52
 %90 = OpLoad %48 %89
 %91 = OpCompositeExtract %1 %90 0
       OpStore %67 %91
 %92 = OpAccessChain %53 %87 %52
 %93 = OpLoad %48 %92
 %94 = OpVectorShuffle %59 %93 %93 0 1
       OpStore %68 %94
 %95 = OpAccessChain %53 %87 %52
 %96 = OpLoad %48 %95
 %97 = OpVectorShuffle %48 %96 %96 0 1 2
       OpStore %69 %97
 %98 = OpLoad %3 %5
 %99 = OpLoad %1 %67
%100 = OpImageSampleImplicitLod %62 %98 %99
       OpStore %70 %100
%101 = OpLoad %7 %9
%102 = OpLoad %59 %68
%103 = OpImageSampleImplicitLod %62 %101 %102
       OpStore %71 %103
%104 = OpLoad %11 %13
%105 = OpLoad %59 %68
%106 = OpImageSampleImplicitLod %62 %104 %105
       OpStore %72 %106
%107 = OpLoad %15 %17
%108 = OpLoad %48 %69
%109 = OpImageSampleImplicitLod %62 %107 %108
       OpStore %73 %109
%110 = OpLoad %19 %21
%111 = OpLoad %48 %69
%112 = OpImageSampleImplicitLod %62 %110 %111
       OpStore %74 %112
%113 = OpLoad %23 %25
%114 = OpLoad %48 %69
%115 = OpImageSampleImplicitLod %62 %113 %114
       OpStore %75 %115
%116 = OpLoad %27 %29
%117 = OpLoad %1 %67
%118 = OpLoad %1 %66
%119 = OpImageSampleDrefImplicitLod %1 %116 %117 %118
       OpStore %76 %119
%120 = OpLoad %31 %33
%121 = OpLoad %59 %68
%122 = OpLoad %1 %66
%123 = OpImageSampleDrefImplicitLod %1 %120 %121 %122
       OpStore %77 %123
%124 = OpLoad %35 %37
%125 = OpLoad %59 %68
%126 = OpLoad %1 %66
%127 = OpImageSampleDrefImplicitLod %1 %124 %125 %126
       OpStore %78 %127
%128 = OpLoad %39 %41
%129 = OpLoad %48 %69
%130 = OpLoad %1 %66
%131 = OpImageSampleDrefImplicitLod %1 %128 %129 %130
       OpStore %79 %131
%132 = OpLoad %43 %45
%133 = OpLoad %48 %69
%134 = OpLoad %1 %66
%135 = OpImageSampleDrefImplicitLod %1 %132 %133 %134
       OpStore %80 %135
%136 = OpLoad %3 %5
%137 = OpLoad %1 %67
%138 = OpLoad %1 %67
%139 = OpDPdx %1 %138
%140 = OpLoad %1 %67
%141 = OpDPdy %1 %140
%142 = OpImageSampleExplicitLod %62 %136 %137 ImageOperands(4) ImageOperands(139) ImageOperands(141)
       OpStore %81 %142
%143 = OpLoad %7 %9
%144 = OpLoad %59 %68
%145 = OpLoad %1 %67
%146 = OpDPdx %1 %145
%147 = OpLoad %1 %67
%148 = OpDPdy %1 %147
%149 = OpImageSampleExplicitLod %62 %143 %144 ImageOperands(4) ImageOperands(146) ImageOperands(148)
       OpStore %82 %149
%150 = OpLoad %11 %13
%151 = OpLoad %59 %68
%152 = OpLoad %59 %68
%153 = OpDPdx %59 %152
%154 = OpLoad %59 %68
%155 = OpDPdy %59 %154
%156 = OpImageSampleExplicitLod %62 %150 %151 ImageOperands(4) ImageOperands(153) ImageOperands(155)
       OpStore %83 %156
%157 = OpLoad %15 %17
%158 = OpLoad %48 %69
%159 = OpLoad %59 %68
%160 = OpDPdx %59 %159
%161 = OpLoad %59 %68
%162 = OpDPdy %59 %161
%163 = OpImageSampleExplicitLod %62 %157 %158 ImageOperands(4) ImageOperands(160) ImageOperands(162)
       OpStore %84 %163
%164 = OpLoad %19 %21
%165 = OpLoad %48 %69
%166 = OpLoad %48 %69
%167 = OpDPdx %48 %166
%168 = OpLoad %48 %69
%169 = OpDPdy %48 %168
%170 = OpImageSampleExplicitLod %62 %164 %165 ImageOperands(4) ImageOperands(167) ImageOperands(169)
       OpStore %85 %170
%171 = OpLoad %23 %25
%172 = OpLoad %48 %69
%173 = OpLoad %48 %69
%174 = OpDPdx %48 %173
%175 = OpLoad %48 %69
%176 = OpDPdy %48 %175
%177 = OpImageSampleExplicitLod %62 %171 %172 ImageOperands(4) ImageOperands(174) ImageOperands(176)
       OpStore %86 %177
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}
	

	WHEN("testing texture offset intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(texture1D)]
module;

[auto_binding]
external
{
	tex1D: sampler1D[f32],
	tex1DArray: sampler1D_array[f32],
	tex2D: sampler2D[f32],
	tex2DArray: sampler2D_array[f32],
	tex3D: sampler3D[f32]
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let uv1f = input.uv.x;
	let uv2f = input.uv.xy;
	let uv3f = input.uv.xyz;

	let sampleResult1 = tex1D.SampleOffset(uv1f, 4);
	let sampleResult2 = tex1DArray.SampleOffset(uv2f, -2);
	let sampleResult3 = tex2D.SampleOffset(uv2f, vec2(1, -4));
	let sampleResult4 = tex2DArray.SampleOffset(uv3f, vec2[i32](1, 1));
	let sampleResult5 = tex3D.SampleOffset(uv3f, vec3(-1, 0, 1));

	let sampleGradResult1 = tex1D.SampleGradOffset(uv1f, ddx(uv1f), ddy(uv1f), -1);
	let sampleGradResult2 = tex1DArray.SampleGradOffset(uv2f, ddx(uv1f), ddy(uv1f), 0);
	let sampleGradResult3 = tex2D.SampleGradOffset(uv2f, ddx(uv2f), ddy(uv2f), vec2(0, 1));
	let sampleGradResult4 = tex2DArray.SampleGradOffset(uv3f, ddx(uv2f), ddy(uv2f), vec2[i32](1, 0));
	let sampleGradResult5 = tex3D.SampleGradOffset(uv3f, ddx(uv3f), ddy(uv3f), vec3[i32](1, 0, -1));
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// sampler1D and sampler1D_array are not supported by GLSL ES
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glES = false;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 6;

		nzsl::GlslWriter::Parameters glslParameters;
		for (unsigned int i = 0; i < 5; ++i)
			glslParameters.bindingMapping.emplace(i, 4 - i);

		ExpectGLSL(*shaderModule, R"(
layout(binding = 4) uniform sampler1D tex1D;
layout(binding = 3) uniform sampler1DArray tex1DArray;
layout(binding = 2) uniform sampler2D tex2D;
layout(binding = 1) uniform sampler2DArray tex2DArray;
layout(binding = 0) uniform sampler3D tex3D;

struct VertOutput
{
	vec3 uv;
};

/**************** Inputs ****************/
layout(location = 0) in vec3 _nzslInuv;

void main()
{
	VertOutput input_;
	input_.uv = _nzslInuv;

	float uv1f = input_.uv.x;
	vec2 uv2f = input_.uv.xy;
	vec3 uv3f = input_.uv.xyz;
	vec4 sampleResult1 = textureOffset(tex1D, uv1f, 4);
	vec4 sampleResult2 = textureOffset(tex1DArray, uv2f, -2);
	vec4 sampleResult3 = textureOffset(tex2D, uv2f, ivec2(1, -4));
	vec4 sampleResult4 = textureOffset(tex2DArray, uv3f, ivec2(1, 1));
	vec4 sampleResult5 = textureOffset(tex3D, uv3f, ivec3(-1, 0, 1));
	vec4 sampleGradResult1 = textureGradOffset(tex1D, uv1f, dFdx(uv1f), dFdy(uv1f), -1);
	vec4 sampleGradResult2 = textureGradOffset(tex1DArray, uv2f, dFdx(uv1f), dFdy(uv1f), 0);
	vec4 sampleGradResult3 = textureGradOffset(tex2D, uv2f, dFdx(uv2f), dFdy(uv2f), ivec2(0, 1));
	vec4 sampleGradResult4 = textureGradOffset(tex2DArray, uv3f, dFdx(uv2f), dFdy(uv2f), ivec2(1, 0));
	vec4 sampleGradResult5 = textureGradOffset(tex3D, uv3f, dFdx(uv3f), dFdy(uv3f), ivec3(1, 0, -1));
}
)", {}, glslEnv, true, glslParameters);

		ExpectNZSL(*shaderModule, R"(
[auto_binding(true)]
external
{
	[set(0), binding(0)] tex1D: sampler1D[f32],
	[set(0), binding(1)] tex1DArray: sampler1D_array[f32],
	[set(0), binding(2)] tex2D: sampler2D[f32],
	[set(0), binding(3)] tex2DArray: sampler2D_array[f32],
	[set(0), binding(4)] tex3D: sampler3D[f32]
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let uv1f: f32 = input.uv.x;
	let uv2f: vec2[f32] = input.uv.xy;
	let uv3f: vec3[f32] = input.uv.xyz;
	let sampleResult1: vec4[f32] = tex1D.SampleOffset(uv1f, 4);
	let sampleResult2: vec4[f32] = tex1DArray.SampleOffset(uv2f, -2);
	let sampleResult3: vec4[f32] = tex2D.SampleOffset(uv2f, vec2(1, -4));
	let sampleResult4: vec4[f32] = tex2DArray.SampleOffset(uv3f, vec2[i32](1, 1));
	let sampleResult5: vec4[f32] = tex3D.SampleOffset(uv3f, vec3(-1, 0, 1));
	let sampleGradResult1: vec4[f32] = tex1D.SampleGradOffset(uv1f, ddx(uv1f), ddy(uv1f), -1);
	let sampleGradResult2: vec4[f32] = tex1DArray.SampleGradOffset(uv2f, ddx(uv1f), ddy(uv1f), 0);
	let sampleGradResult3: vec4[f32] = tex2D.SampleGradOffset(uv2f, ddx(uv2f), ddy(uv2f), vec2(0, 1));
	let sampleGradResult4: vec4[f32] = tex2DArray.SampleGradOffset(uv3f, ddx(uv2f), ddy(uv2f), vec2[i32](1, 0));
	let sampleGradResult5: vec4[f32] = tex3D.SampleGradOffset(uv3f, ddx(uv3f), ddy(uv3f), vec3[i32](1, 0, -1));
}
)");

		ExpectSPIRV(*shaderModule, R"(
       OpCapability Capability(Shader)
       OpCapability Capability(Sampled1D)
       OpMemoryModel AddressingModel(Logical) MemoryModel(GLSL450)
       OpEntryPoint ExecutionModel(Fragment) %51 "main" %26
       OpExecutionMode %51 ExecutionMode(OriginUpperLeft)
       OpSource SourceLanguage(NZSL) 4198400
       OpSourceExtension "Version: 1.1"
       OpName %30 "VertOutput"
       OpMemberName %30 0 "uv"
       OpName %5 "tex1D"
       OpName %9 "tex1DArray"
       OpName %13 "tex2D"
       OpName %17 "tex2DArray"
       OpName %21 "tex3D"
       OpName %26 "uv"
       OpName %51 "main"
       OpDecorate %5 Decoration(Binding) 0
       OpDecorate %5 Decoration(DescriptorSet) 0
       OpDecorate %9 Decoration(Binding) 1
       OpDecorate %9 Decoration(DescriptorSet) 0
       OpDecorate %13 Decoration(Binding) 2
       OpDecorate %13 Decoration(DescriptorSet) 0
       OpDecorate %17 Decoration(Binding) 3
       OpDecorate %17 Decoration(DescriptorSet) 0
       OpDecorate %21 Decoration(Binding) 4
       OpDecorate %21 Decoration(DescriptorSet) 0
       OpDecorate %26 Decoration(Location) 0
       OpMemberDecorate %30 0 Decoration(Offset) 0
  %1 = OpTypeFloat 32
  %2 = OpTypeImage %1 Dim(Dim1D) 0 0 0 1 ImageFormat(Unknown)
  %3 = OpTypeSampledImage %2
  %4 = OpTypePointer StorageClass(UniformConstant) %3
  %6 = OpTypeImage %1 Dim(Dim1D) 0 1 0 1 ImageFormat(Unknown)
  %7 = OpTypeSampledImage %6
  %8 = OpTypePointer StorageClass(UniformConstant) %7
 %10 = OpTypeImage %1 Dim(Dim2D) 0 0 0 1 ImageFormat(Unknown)
 %11 = OpTypeSampledImage %10
 %12 = OpTypePointer StorageClass(UniformConstant) %11
 %14 = OpTypeImage %1 Dim(Dim2D) 0 1 0 1 ImageFormat(Unknown)
 %15 = OpTypeSampledImage %14
 %16 = OpTypePointer StorageClass(UniformConstant) %15
 %18 = OpTypeImage %1 Dim(Dim3D) 0 0 0 1 ImageFormat(Unknown)
 %19 = OpTypeSampledImage %18
 %20 = OpTypePointer StorageClass(UniformConstant) %19
 %22 = OpTypeVoid
 %23 = OpTypeFunction %22
 %24 = OpTypeVector %1 3
 %25 = OpTypePointer StorageClass(Input) %24
 %27 = OpTypeInt 32 1
 %28 = OpConstant %27 i32(0)
 %29 = OpTypePointer StorageClass(Function) %24
 %30 = OpTypeStruct %24
 %31 = OpTypePointer StorageClass(Function) %30
 %32 = OpTypePointer StorageClass(Function) %1
 %33 = OpConstant %27 i32(1)
 %34 = OpTypeVector %1 2
 %35 = OpTypePointer StorageClass(Function) %34
 %36 = OpConstant %27 i32(2)
 %37 = OpConstant %27 i32(4)
 %38 = OpTypeVector %1 4
 %39 = OpTypePointer StorageClass(Function) %38
 %40 = OpConstant %27 i32(-2)
 %41 = OpTypeVector %27 2
 %42 = OpConstant %27 i32(-4)
 %43 = OpConstantComposite %41 %33 %42
 %44 = OpConstantComposite %41 %33 %33
 %45 = OpTypeVector %27 3
 %46 = OpConstant %27 i32(-1)
 %47 = OpConstantComposite %45 %46 %28 %33
 %48 = OpConstantComposite %41 %28 %33
 %49 = OpConstantComposite %41 %33 %28
 %50 = OpConstantComposite %45 %33 %28 %46
  %5 = OpVariable %4 StorageClass(UniformConstant)
  %9 = OpVariable %8 StorageClass(UniformConstant)
 %13 = OpVariable %12 StorageClass(UniformConstant)
 %17 = OpVariable %16 StorageClass(UniformConstant)
 %21 = OpVariable %20 StorageClass(UniformConstant)
 %26 = OpVariable %25 StorageClass(Input)
 %51 = OpFunction %22 FunctionControl(0) %23
 %52 = OpLabel
 %53 = OpVariable %32 StorageClass(Function)
 %54 = OpVariable %35 StorageClass(Function)
 %55 = OpVariable %29 StorageClass(Function)
 %56 = OpVariable %39 StorageClass(Function)
 %57 = OpVariable %39 StorageClass(Function)
 %58 = OpVariable %39 StorageClass(Function)
 %59 = OpVariable %39 StorageClass(Function)
 %60 = OpVariable %39 StorageClass(Function)
 %61 = OpVariable %39 StorageClass(Function)
 %62 = OpVariable %39 StorageClass(Function)
 %63 = OpVariable %39 StorageClass(Function)
 %64 = OpVariable %39 StorageClass(Function)
 %65 = OpVariable %39 StorageClass(Function)
 %66 = OpVariable %31 StorageClass(Function)
 %67 = OpAccessChain %29 %66 %28
       OpCopyMemory %67 %26
 %68 = OpAccessChain %29 %66 %28
 %69 = OpLoad %24 %68
 %70 = OpCompositeExtract %1 %69 0
       OpStore %53 %70
 %71 = OpAccessChain %29 %66 %28
 %72 = OpLoad %24 %71
 %73 = OpVectorShuffle %34 %72 %72 0 1
       OpStore %54 %73
 %74 = OpAccessChain %29 %66 %28
 %75 = OpLoad %24 %74
 %76 = OpVectorShuffle %24 %75 %75 0 1 2
       OpStore %55 %76
 %77 = OpLoad %3 %5
 %78 = OpLoad %1 %53
 %79 = OpImageSampleImplicitLod %38 %77 %78 ImageOperands(8) ImageOperands(37)
       OpStore %56 %79
 %80 = OpLoad %7 %9
 %81 = OpLoad %34 %54
 %82 = OpImageSampleImplicitLod %38 %80 %81 ImageOperands(8) ImageOperands(40)
       OpStore %57 %82
 %83 = OpLoad %11 %13
 %84 = OpLoad %34 %54
 %85 = OpImageSampleImplicitLod %38 %83 %84 ImageOperands(8) ImageOperands(43)
       OpStore %58 %85
 %86 = OpLoad %15 %17
 %87 = OpLoad %24 %55
 %88 = OpImageSampleImplicitLod %38 %86 %87 ImageOperands(8) ImageOperands(44)
       OpStore %59 %88
 %89 = OpLoad %19 %21
 %90 = OpLoad %24 %55
 %91 = OpImageSampleImplicitLod %38 %89 %90 ImageOperands(8) ImageOperands(47)
       OpStore %60 %91
 %92 = OpLoad %3 %5
 %93 = OpLoad %1 %53
 %94 = OpLoad %1 %53
 %95 = OpDPdx %1 %94
 %96 = OpLoad %1 %53
 %97 = OpDPdy %1 %96
 %98 = OpImageSampleExplicitLod %38 %92 %93 ImageOperands(12) ImageOperands(95) ImageOperands(97) ImageOperands(46)
       OpStore %61 %98
 %99 = OpLoad %7 %9
%100 = OpLoad %34 %54
%101 = OpLoad %1 %53
%102 = OpDPdx %1 %101
%103 = OpLoad %1 %53
%104 = OpDPdy %1 %103
%105 = OpImageSampleExplicitLod %38 %99 %100 ImageOperands(12) ImageOperands(102) ImageOperands(104) ImageOperands(28)
       OpStore %62 %105
%106 = OpLoad %11 %13
%107 = OpLoad %34 %54
%108 = OpLoad %34 %54
%109 = OpDPdx %34 %108
%110 = OpLoad %34 %54
%111 = OpDPdy %34 %110
%112 = OpImageSampleExplicitLod %38 %106 %107 ImageOperands(12) ImageOperands(109) ImageOperands(111) ImageOperands(48)
       OpStore %63 %112
%113 = OpLoad %15 %17
%114 = OpLoad %24 %55
%115 = OpLoad %34 %54
%116 = OpDPdx %34 %115
%117 = OpLoad %34 %54
%118 = OpDPdy %34 %117
%119 = OpImageSampleExplicitLod %38 %113 %114 ImageOperands(12) ImageOperands(116) ImageOperands(118) ImageOperands(49)
       OpStore %64 %119
%120 = OpLoad %19 %21
%121 = OpLoad %24 %55
%122 = OpLoad %24 %55
%123 = OpDPdx %24 %122
%124 = OpLoad %24 %55
%125 = OpDPdy %24 %124
%126 = OpImageSampleExplicitLod %38 %120 %121 ImageOperands(12) ImageOperands(123) ImageOperands(125) ImageOperands(50)
       OpStore %65 %126
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing texture sample level offset intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(texture1D)]
module;

[auto_binding]
external
{
	tex1D: sampler1D[f32],
	tex1DArray: sampler1D_array[f32],
	tex2D: sampler2D[f32],
	tex2DArray: sampler2D_array[f32],
	tex3D: sampler3D[f32]
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let uv1f = input.uv.x;
	let uv2f = input.uv.xy;
	let uv3f = input.uv.xyz;

	let sampleLevelResult1 = tex1D.SampleLevelOffset(uv1f, 0.0, 4);
	let sampleLevelResult2 = tex1DArray.SampleLevelOffset(uv2f, 1.0, -2);
	let sampleLevelResult3 = tex2D.SampleLevelOffset(uv2f, 2.0, vec2(1, -4));
	let sampleLevelResult4 = tex2DArray.SampleLevelOffset(uv3f, 3.0, vec2[i32](1, 1));
	let sampleLevelResult5 = tex3D.SampleLevelOffset(uv3f, 4.0, vec3(-1, 0, 1));
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// sampler1D and sampler1D_array are not supported by GLSL ES
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glES = false;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 6;

		nzsl::GlslWriter::Parameters glslParameters;
		for (unsigned int i = 0; i < 5; ++i)
			glslParameters.bindingMapping.emplace(i, 4 - i);

		ExpectGLSL(*shaderModule, R"(
layout(binding = 4) uniform sampler1D tex1D;
layout(binding = 3) uniform sampler1DArray tex1DArray;
layout(binding = 2) uniform sampler2D tex2D;
layout(binding = 1) uniform sampler2DArray tex2DArray;
layout(binding = 0) uniform sampler3D tex3D;

struct VertOutput
{
	vec3 uv;
};

/**************** Inputs ****************/
layout(location = 0) in vec3 _nzslInuv;

void main()
{
	VertOutput input_;
	input_.uv = _nzslInuv;

	float uv1f = input_.uv.x;
	vec2 uv2f = input_.uv.xy;
	vec3 uv3f = input_.uv.xyz;
	vec4 sampleLevelResult1 = textureLodOffset(tex1D, uv1f, 0.0, 4);
	vec4 sampleLevelResult2 = textureLodOffset(tex1DArray, uv2f, 1.0, -2);
	vec4 sampleLevelResult3 = textureLodOffset(tex2D, uv2f, 2.0, ivec2(1, -4));
	vec4 sampleLevelResult4 = textureLodOffset(tex2DArray, uv3f, 3.0, ivec2(1, 1));
	vec4 sampleLevelResult5 = textureLodOffset(tex3D, uv3f, 4.0, ivec3(-1, 0, 1));
}
)", {}, glslEnv, true, glslParameters);

		ExpectNZSL(*shaderModule, R"(
[auto_binding(true)]
external
{
	[set(0), binding(0)] tex1D: sampler1D[f32],
	[set(0), binding(1)] tex1DArray: sampler1D_array[f32],
	[set(0), binding(2)] tex2D: sampler2D[f32],
	[set(0), binding(3)] tex2DArray: sampler2D_array[f32],
	[set(0), binding(4)] tex3D: sampler3D[f32]
}

struct VertOutput
{
	[location(0)] uv: vec3[f32]
}

[entry(frag)]
fn main(input: VertOutput)
{
	let uv1f: f32 = input.uv.x;
	let uv2f: vec2[f32] = input.uv.xy;
	let uv3f: vec3[f32] = input.uv.xyz;
	let sampleLevelResult1: vec4[f32] = tex1D.SampleLevelOffset(uv1f, 0.0, 4);
	let sampleLevelResult2: vec4[f32] = tex1DArray.SampleLevelOffset(uv2f, 1.0, -2);
	let sampleLevelResult3: vec4[f32] = tex2D.SampleLevelOffset(uv2f, 2.0, vec2(1, -4));
	let sampleLevelResult4: vec4[f32] = tex2DArray.SampleLevelOffset(uv3f, 3.0, vec2[i32](1, 1));
	let sampleLevelResult5: vec4[f32] = tex3D.SampleLevelOffset(uv3f, 4.0, vec3(-1, 0, 1));
}
)");

		ExpectSPIRV(*shaderModule, R"(
OpCapability Capability(Shader)
      OpCapability Capability(Sampled1D)
      OpMemoryModel AddressingModel(Logical) MemoryModel(GLSL450)
      OpEntryPoint ExecutionModel(Fragment) %53 "main" %26
      OpExecutionMode %53 ExecutionMode(OriginUpperLeft)
      OpSource SourceLanguage(NZSL) 4198400
      OpSourceExtension "Version: 1.1"
      OpName %30 "VertOutput"
      OpMemberName %30 0 "uv"
      OpName %5 "tex1D"
      OpName %9 "tex1DArray"
      OpName %13 "tex2D"
      OpName %17 "tex2DArray"
      OpName %21 "tex3D"
      OpName %26 "uv"
      OpName %53 "main"
      OpDecorate %5 Decoration(Binding) 0
      OpDecorate %5 Decoration(DescriptorSet) 0
      OpDecorate %9 Decoration(Binding) 1
      OpDecorate %9 Decoration(DescriptorSet) 0
      OpDecorate %13 Decoration(Binding) 2
      OpDecorate %13 Decoration(DescriptorSet) 0
      OpDecorate %17 Decoration(Binding) 3
      OpDecorate %17 Decoration(DescriptorSet) 0
      OpDecorate %21 Decoration(Binding) 4
      OpDecorate %21 Decoration(DescriptorSet) 0
      OpDecorate %26 Decoration(Location) 0
      OpMemberDecorate %30 0 Decoration(Offset) 0
 %1 = OpTypeFloat 32
 %2 = OpTypeImage %1 Dim(Dim1D) 0 0 0 1 ImageFormat(Unknown)
 %3 = OpTypeSampledImage %2
 %4 = OpTypePointer StorageClass(UniformConstant) %3
 %6 = OpTypeImage %1 Dim(Dim1D) 0 1 0 1 ImageFormat(Unknown)
 %7 = OpTypeSampledImage %6
 %8 = OpTypePointer StorageClass(UniformConstant) %7
%10 = OpTypeImage %1 Dim(Dim2D) 0 0 0 1 ImageFormat(Unknown)
%11 = OpTypeSampledImage %10
%12 = OpTypePointer StorageClass(UniformConstant) %11
%14 = OpTypeImage %1 Dim(Dim2D) 0 1 0 1 ImageFormat(Unknown)
%15 = OpTypeSampledImage %14
%16 = OpTypePointer StorageClass(UniformConstant) %15
%18 = OpTypeImage %1 Dim(Dim3D) 0 0 0 1 ImageFormat(Unknown)
%19 = OpTypeSampledImage %18
%20 = OpTypePointer StorageClass(UniformConstant) %19
%22 = OpTypeVoid
%23 = OpTypeFunction %22
%24 = OpTypeVector %1 3
%25 = OpTypePointer StorageClass(Input) %24
%27 = OpTypeInt 32 1
%28 = OpConstant %27 i32(0)
%29 = OpTypePointer StorageClass(Function) %24
%30 = OpTypeStruct %24
%31 = OpTypePointer StorageClass(Function) %30
%32 = OpTypePointer StorageClass(Function) %1
%33 = OpConstant %27 i32(1)
%34 = OpTypeVector %1 2
%35 = OpTypePointer StorageClass(Function) %34
%36 = OpConstant %27 i32(2)
%37 = OpConstant %1 f32(0)
%38 = OpConstant %27 i32(4)
%39 = OpTypeVector %1 4
%40 = OpTypePointer StorageClass(Function) %39
%41 = OpConstant %1 f32(1)
%42 = OpConstant %27 i32(-2)
%43 = OpConstant %1 f32(2)
%44 = OpTypeVector %27 2
%45 = OpConstant %27 i32(-4)
%46 = OpConstantComposite %44 %33 %45
%47 = OpConstant %1 f32(3)
%48 = OpConstantComposite %44 %33 %33
%49 = OpConstant %1 f32(4)
%50 = OpTypeVector %27 3
%51 = OpConstant %27 i32(-1)
%52 = OpConstantComposite %50 %51 %28 %33
 %5 = OpVariable %4 StorageClass(UniformConstant)
 %9 = OpVariable %8 StorageClass(UniformConstant)
%13 = OpVariable %12 StorageClass(UniformConstant)
%17 = OpVariable %16 StorageClass(UniformConstant)
%21 = OpVariable %20 StorageClass(UniformConstant)
%26 = OpVariable %25 StorageClass(Input)
%53 = OpFunction %22 FunctionControl(0) %23
%54 = OpLabel
%55 = OpVariable %32 StorageClass(Function)
%56 = OpVariable %35 StorageClass(Function)
%57 = OpVariable %29 StorageClass(Function)
%58 = OpVariable %40 StorageClass(Function)
%59 = OpVariable %40 StorageClass(Function)
%60 = OpVariable %40 StorageClass(Function)
%61 = OpVariable %40 StorageClass(Function)
%62 = OpVariable %40 StorageClass(Function)
%63 = OpVariable %31 StorageClass(Function)
%64 = OpAccessChain %29 %63 %28
      OpCopyMemory %64 %26
%65 = OpAccessChain %29 %63 %28
%66 = OpLoad %24 %65
%67 = OpCompositeExtract %1 %66 0
      OpStore %55 %67
%68 = OpAccessChain %29 %63 %28
%69 = OpLoad %24 %68
%70 = OpVectorShuffle %34 %69 %69 0 1
      OpStore %56 %70
%71 = OpAccessChain %29 %63 %28
%72 = OpLoad %24 %71
%73 = OpVectorShuffle %24 %72 %72 0 1 2
      OpStore %57 %73
%74 = OpLoad %3 %5
%75 = OpLoad %1 %55
%76 = OpImageSampleExplicitLod %39 %74 %75 ImageOperands(10) ImageOperands(37) ImageOperands(38)
      OpStore %58 %76
%77 = OpLoad %7 %9
%78 = OpLoad %34 %56
%79 = OpImageSampleExplicitLod %39 %77 %78 ImageOperands(10) ImageOperands(41) ImageOperands(42)
      OpStore %59 %79
%80 = OpLoad %11 %13
%81 = OpLoad %34 %56
%82 = OpImageSampleExplicitLod %39 %80 %81 ImageOperands(10) ImageOperands(43) ImageOperands(46)
      OpStore %60 %82
%83 = OpLoad %15 %17
%84 = OpLoad %24 %57
%85 = OpImageSampleExplicitLod %39 %83 %84 ImageOperands(10) ImageOperands(47) ImageOperands(48)
      OpStore %61 %85
%86 = OpLoad %19 %21
%87 = OpLoad %24 %57
%88 = OpImageSampleExplicitLod %39 %86 %87 ImageOperands(10) ImageOperands(49) ImageOperands(52)
      OpStore %62 %88
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing math intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	// values don't matter here
	let d1: f64 = 4.2;
	let d2: f64 = 133.7;
	let d3: f64 = -123.4;
	let f1 = 4.2;
	let f2 = 133.7;
	let f3 = -123.4;
	let i1 = 42;
	let i2 = 1337;
	let i3 = -1234;
	let u1: u32 = 42;
	let u2: u32 = 1337;
	let u3: u32 = 123456789;
	let uv = vec2[f32](0.0, 1.0);
	let v1 = vec3[f32](0.0, 1.0, 2.0);
	let v2 = vec3[f32](2.0, 1.0, 0.0);
	let v3 = vec3[f32](1.0, 0.0, 2.0);
	let dv1 = vec3[f64](0.0, 1.0, 2.0);
	let dv2 = vec3[f64](2.0, 1.0, 0.0);
	let dv3 = vec3[f64](1.0, 0.0, 2.0);
	let iv1 = vec3[i32](0, 1, 2);
	let iv2 = vec3[i32](2, 1, 0);
	let iv3 = vec3[i32](1, 0, 2);
	let uv1 = vec3[u32](0, 1, 2);
	let uv2 = vec3[u32](2, 1, 0);
	let uv3 = vec3[u32](1, 0, 2);

	let absResult1 = abs(f1);
	let absResult2 = abs(v1);
	let absResult3 = abs(d1);
	let absResult3 = abs(dv1);
	let ceilResult1 = ceil(f1);
	let ceilResult2 = ceil(v1);
	let ceilResult3 = ceil(d1);
	let ceilResult4 = ceil(dv1);
	let clampResult1 = clamp(f1, f3, f2);
	let clampResult2 = clamp(v1, v3, v2);
	let clampResult3 = clamp(d1, d3, d2);
	let clampResult4 = clamp(dv1, dv3, dv2);
	let crossResult1 = cross(v1, v2);
	let crossResult2 = cross(dv1, dv2);
	let distanceResult1 = distance(v1, v2);
	let distanceResult2 = distance(dv1, dv2);
	let dotResult1 = dot(v1, v2);
	let dotResult2 = dot(dv1, dv2);
	let expResult1 = exp(v1);
	let expResult2 = exp(f1);
	let exp2Result1 = exp2(v1);
	let exp2Result2 = exp2(f1);
	let floorResult1 = floor(f1);
	let floorResult2 = floor(v1);
	let floorResult3 = floor(d1);
	let floorResult4 = floor(dv1);
	let fractResult1 = fract(f1);
	let fractResult2 = fract(v1);
	let fractResult3 = fract(d1);
	let fractResult4 = fract(dv1);
	let rsqrtResult1 = rsqrt(f1);
	let rsqrtResult2 = rsqrt(v1);
	let rsqrtResult3 = rsqrt(d1);
	let rsqrtResult4 = rsqrt(dv1);
	let lengthResult1 = length(v1);
	let lengthResult2 = length(dv1);
	let lerpResult1 = lerp(f1, f3, f2);
	let lerpResult2 = lerp(v1, v3, v2);
	let lerpResult3 = lerp(d1, d3, d2);
	let lerpResult4 = lerp(dv1, dv3, dv2);
	let logResult1 = log(v1);
	let logResult2 = log(f1);
	let log2Result1 = log2(v1);
	let log2Result2 = log2(f1);
	let maxResult1 = max(f1, f2);
	let maxResult2 = max(i1, i2);
	let maxResult3 = max(u1, u2);
	let maxResult4 = max(v1, v2);
	let maxResult5 = max(dv1, dv2);
	let maxResult6 = max(iv1, iv2);
	let maxResult7 = max(uv1, uv2);
	let minResult1 = min(f1, f2);
	let minResult2 = min(i1, i2);
	let minResult3 = min(u1, u2);
	let minResult4 = min(v1, v2);
	let minResult5 = min(dv1, dv2);
	let minResult6 = min(iv1, iv2);
	let minResult7 = min(uv1, uv2);
	let normalizeResult1 = normalize(v1);
	let normalizeResult2 = normalize(dv1);
	let powResult1 = pow(f1, f2);
	let powResult2 = pow(v1, v2);
	let reflectResult1 = reflect(v1, v2);
	let reflectResult2 = reflect(dv1, dv2);
	let roundResult1 = round(f1);
	let roundResult2 = round(v1);
	let roundResult3 = round(d1);
	let roundResult4 = round(dv1);
	let roundevenResult1 = roundeven(f1);
	let roundevenResult2 = roundeven(v1);
	let roundevenResult3 = roundeven(d1);
	let roundevenResult4 = roundeven(dv1);
	let signResult1 = sign(f1);
	let signResult2 = sign(i1);
	let signResult3 = sign(d1);
	let signResult4 = sign(v1);
	let signResult5 = sign(dv1);
	let signResult6 = sign(iv1);
	let smoothStepResult1 = smoothstep(f1, f2, f3);
	let smoothStepResult2 = smoothstep(v1, v2, v3);
	let smoothStepResult1 = smoothstep(d1, d2, d3);
	let smoothStepResult2 = smoothstep(dv1, dv2, dv3);
	let sqrtResult1 = sqrt(f1);
	let sqrtResult2 = sqrt(v1);
	let sqrtResult3 = sqrt(d1);
	let sqrtResult4 = sqrt(dv1);
	let stepResult1 = step(f1, f2);
	let stepResult2 = step(v1, v2);
	let stepResult1 = step(d1, d2);
	let stepResult2 = step(dv1, dv2);
	let truncResult1 = trunc(f1);
	let truncResult2 = trunc(v1);
	let truncResult3 = trunc(d1);
	let truncResult4 = trunc(dv1);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// We need GLSL 4.0 for fp64
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 0;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
void main()
{
	double d1 = 4.2lf;
	double d2 = 133.699999999999989lf;
	double d3 = -123.400000000000006lf;
	float f1 = 4.2;
	float f2 = 133.699997;
	float f3 = -123.400002;
	int i1 = 42;
	int i2 = 1337;
	int i3 = -1234;
	uint u1 = 42u;
	uint u2 = 1337u;
	uint u3 = 123456789u;
	vec2 uv = vec2(0.0, 1.0);
	vec3 v1 = vec3(0.0, 1.0, 2.0);
	vec3 v2 = vec3(2.0, 1.0, 0.0);
	vec3 v3 = vec3(1.0, 0.0, 2.0);
	dvec3 dv1 = dvec3(0.0lf, 1.0lf, 2.0lf);
	dvec3 dv2 = dvec3(2.0lf, 1.0lf, 0.0lf);
	dvec3 dv3 = dvec3(1.0lf, 0.0lf, 2.0lf);
	ivec3 iv1 = ivec3(0, 1, 2);
	ivec3 iv2 = ivec3(2, 1, 0);
	ivec3 iv3 = ivec3(1, 0, 2);
	uvec3 uv1 = uvec3(0u, 1u, 2u);
	uvec3 uv2 = uvec3(2u, 1u, 0u);
	uvec3 uv3 = uvec3(1u, 0u, 2u);
	float absResult1 = abs(f1);
	vec3 absResult2 = abs(v1);
	double absResult3 = abs(d1);
	dvec3 absResult3_2 = abs(dv1);
	float ceilResult1 = ceil(f1);
	vec3 ceilResult2 = ceil(v1);
	double ceilResult3 = ceil(d1);
	dvec3 ceilResult4 = ceil(dv1);
	float clampResult1 = clamp(f1, f3, f2);
	vec3 clampResult2 = clamp(v1, v3, v2);
	double clampResult3 = clamp(d1, d3, d2);
	dvec3 clampResult4 = clamp(dv1, dv3, dv2);
	vec3 crossResult1 = cross(v1, v2);
	dvec3 crossResult2 = cross(dv1, dv2);
	float distanceResult1 = distance(v1, v2);
	double distanceResult2 = distance(dv1, dv2);
	float dotResult1 = dot(v1, v2);
	double dotResult2 = dot(dv1, dv2);
	vec3 expResult1 = exp(v1);
	float expResult2 = exp(f1);
	vec3 exp2Result1 = exp2(v1);
	float exp2Result2 = exp2(f1);
	float floorResult1 = floor(f1);
	vec3 floorResult2 = floor(v1);
	double floorResult3 = floor(d1);
	dvec3 floorResult4 = floor(dv1);
	float fractResult1 = fract(f1);
	vec3 fractResult2 = fract(v1);
	double fractResult3 = fract(d1);
	dvec3 fractResult4 = fract(dv1);
	float rsqrtResult1 = inversesqrt(f1);
	vec3 rsqrtResult2 = inversesqrt(v1);
	double rsqrtResult3 = inversesqrt(d1);
	dvec3 rsqrtResult4 = inversesqrt(dv1);
	float lengthResult1 = length(v1);
	double lengthResult2 = length(dv1);
	float lerpResult1 = mix(f1, f3, f2);
	vec3 lerpResult2 = mix(v1, v3, v2);
	double lerpResult3 = mix(d1, d3, d2);
	dvec3 lerpResult4 = mix(dv1, dv3, dv2);
	vec3 logResult1 = log(v1);
	float logResult2 = log(f1);
	vec3 log2Result1 = log2(v1);
	float log2Result2 = log2(f1);
	float maxResult1 = max(f1, f2);
	int maxResult2 = max(i1, i2);
	uint maxResult3 = max(u1, u2);
	vec3 maxResult4 = max(v1, v2);
	dvec3 maxResult5 = max(dv1, dv2);
	ivec3 maxResult6 = max(iv1, iv2);
	uvec3 maxResult7 = max(uv1, uv2);
	float minResult1 = min(f1, f2);
	int minResult2 = min(i1, i2);
	uint minResult3 = min(u1, u2);
	vec3 minResult4 = min(v1, v2);
	dvec3 minResult5 = min(dv1, dv2);
	ivec3 minResult6 = min(iv1, iv2);
	uvec3 minResult7 = min(uv1, uv2);
	vec3 normalizeResult1 = normalize(v1);
	dvec3 normalizeResult2 = normalize(dv1);
	float powResult1 = pow(f1, f2);
	vec3 powResult2 = pow(v1, v2);
	vec3 reflectResult1 = reflect(v1, v2);
	dvec3 reflectResult2 = reflect(dv1, dv2);
	float roundResult1 = round(f1);
	vec3 roundResult2 = round(v1);
	double roundResult3 = round(d1);
	dvec3 roundResult4 = round(dv1);
	float roundevenResult1 = roundEven(f1);
	vec3 roundevenResult2 = roundEven(v1);
	double roundevenResult3 = roundEven(d1);
	dvec3 roundevenResult4 = roundEven(dv1);
	float signResult1 = sign(f1);
	int signResult2 = sign(i1);
	double signResult3 = sign(d1);
	vec3 signResult4 = sign(v1);
	dvec3 signResult5 = sign(dv1);
	ivec3 signResult6 = sign(iv1);
	float smoothStepResult1 = smoothstep(f1, f2, f3);
	vec3 smoothStepResult2 = smoothstep(v1, v2, v3);
	double smoothStepResult1_2 = smoothstep(d1, d2, d3);
	dvec3 smoothStepResult2_2 = smoothstep(dv1, dv2, dv3);
	float sqrtResult1 = sqrt(f1);
	vec3 sqrtResult2 = sqrt(v1);
	double sqrtResult3 = sqrt(d1);
	dvec3 sqrtResult4 = sqrt(dv1);
	float stepResult1 = step(f1, f2);
	vec3 stepResult2 = step(v1, v2);
	double stepResult1_2 = step(d1, d2);
	dvec3 stepResult2_2 = step(dv1, dv2);
	float truncResult1 = trunc(f1);
	vec3 truncResult2 = trunc(v1);
	double truncResult3 = trunc(d1);
	dvec3 truncResult4 = trunc(dv1);
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
fn main()
{
	let d1: f64 = 4.2;
	let d2: f64 = 133.699999999999989;
	let d3: f64 = -123.400000000000006;
	let f1: f32 = 4.2;
	let f2: f32 = 133.699999999999989;
	let f3: f32 = -123.400000000000006;
	let i1: i32 = 42;
	let i2: i32 = 1337;
	let i3: i32 = -1234;
	let u1: u32 = 42;
	let u2: u32 = 1337;
	let u3: u32 = 123456789;
	let uv: vec2[f32] = vec2[f32](0.0, 1.0);
	let v1: vec3[f32] = vec3[f32](0.0, 1.0, 2.0);
	let v2: vec3[f32] = vec3[f32](2.0, 1.0, 0.0);
	let v3: vec3[f32] = vec3[f32](1.0, 0.0, 2.0);
	let dv1: vec3[f64] = vec3[f64](0.0, 1.0, 2.0);
	let dv2: vec3[f64] = vec3[f64](2.0, 1.0, 0.0);
	let dv3: vec3[f64] = vec3[f64](1.0, 0.0, 2.0);
	let iv1: vec3[i32] = vec3[i32](0, 1, 2);
	let iv2: vec3[i32] = vec3[i32](2, 1, 0);
	let iv3: vec3[i32] = vec3[i32](1, 0, 2);
	let uv1: vec3[u32] = vec3[u32](0, 1, 2);
	let uv2: vec3[u32] = vec3[u32](2, 1, 0);
	let uv3: vec3[u32] = vec3[u32](1, 0, 2);
	let absResult1: f32 = abs(f1);
	let absResult2: vec3[f32] = abs(v1);
	let absResult3: f64 = abs(d1);
	let absResult3: vec3[f64] = abs(dv1);
	let ceilResult1: f32 = ceil(f1);
	let ceilResult2: vec3[f32] = ceil(v1);
	let ceilResult3: f64 = ceil(d1);
	let ceilResult4: vec3[f64] = ceil(dv1);
	let clampResult1: f32 = clamp(f1, f3, f2);
	let clampResult2: vec3[f32] = clamp(v1, v3, v2);
	let clampResult3: f64 = clamp(d1, d3, d2);
	let clampResult4: vec3[f64] = clamp(dv1, dv3, dv2);
	let crossResult1: vec3[f32] = cross(v1, v2);
	let crossResult2: vec3[f64] = cross(dv1, dv2);
	let distanceResult1: f32 = distance(v1, v2);
	let distanceResult2: f64 = distance(dv1, dv2);
	let dotResult1: f32 = dot(v1, v2);
	let dotResult2: f64 = dot(dv1, dv2);
	let expResult1: vec3[f32] = exp(v1);
	let expResult2: f32 = exp(f1);
	let exp2Result1: vec3[f32] = exp2(v1);
	let exp2Result2: f32 = exp2(f1);
	let floorResult1: f32 = floor(f1);
	let floorResult2: vec3[f32] = floor(v1);
	let floorResult3: f64 = floor(d1);
	let floorResult4: vec3[f64] = floor(dv1);
	let fractResult1: f32 = fract(f1);
	let fractResult2: vec3[f32] = fract(v1);
	let fractResult3: f64 = fract(d1);
	let fractResult4: vec3[f64] = fract(dv1);
	let rsqrtResult1: f32 = rsqrt(f1);
	let rsqrtResult2: vec3[f32] = rsqrt(v1);
	let rsqrtResult3: f64 = rsqrt(d1);
	let rsqrtResult4: vec3[f64] = rsqrt(dv1);
	let lengthResult1: f32 = length(v1);
	let lengthResult2: f64 = length(dv1);
	let lerpResult1: f32 = lerp(f1, f3, f2);
	let lerpResult2: vec3[f32] = lerp(v1, v3, v2);
	let lerpResult3: f64 = lerp(d1, d3, d2);
	let lerpResult4: vec3[f64] = lerp(dv1, dv3, dv2);
	let logResult1: vec3[f32] = log(v1);
	let logResult2: f32 = log(f1);
	let log2Result1: vec3[f32] = log2(v1);
	let log2Result2: f32 = log2(f1);
	let maxResult1: f32 = max(f1, f2);
	let maxResult2: i32 = max(i1, i2);
	let maxResult3: u32 = max(u1, u2);
	let maxResult4: vec3[f32] = max(v1, v2);
	let maxResult5: vec3[f64] = max(dv1, dv2);
	let maxResult6: vec3[i32] = max(iv1, iv2);
	let maxResult7: vec3[u32] = max(uv1, uv2);
	let minResult1: f32 = min(f1, f2);
	let minResult2: i32 = min(i1, i2);
	let minResult3: u32 = min(u1, u2);
	let minResult4: vec3[f32] = min(v1, v2);
	let minResult5: vec3[f64] = min(dv1, dv2);
	let minResult6: vec3[i32] = min(iv1, iv2);
	let minResult7: vec3[u32] = min(uv1, uv2);
	let normalizeResult1: vec3[f32] = normalize(v1);
	let normalizeResult2: vec3[f64] = normalize(dv1);
	let powResult1: f32 = pow(f1, f2);
	let powResult2: vec3[f32] = pow(v1, v2);
	let reflectResult1: vec3[f32] = reflect(v1, v2);
	let reflectResult2: vec3[f64] = reflect(dv1, dv2);
	let roundResult1: f32 = round(f1);
	let roundResult2: vec3[f32] = round(v1);
	let roundResult3: f64 = round(d1);
	let roundResult4: vec3[f64] = round(dv1);
	let roundevenResult1: f32 = roundeven(f1);
	let roundevenResult2: vec3[f32] = roundeven(v1);
	let roundevenResult3: f64 = roundeven(d1);
	let roundevenResult4: vec3[f64] = roundeven(dv1);
	let signResult1: f32 = sign(f1);
	let signResult2: i32 = sign(i1);
	let signResult3: f64 = sign(d1);
	let signResult4: vec3[f32] = sign(v1);
	let signResult5: vec3[f64] = sign(dv1);
	let signResult6: vec3[i32] = sign(iv1);
	let smoothStepResult1: f32 = smoothstep(f1, f2, f3);
	let smoothStepResult2: vec3[f32] = smoothstep(v1, v2, v3);
	let smoothStepResult1: f64 = smoothstep(d1, d2, d3);
	let smoothStepResult2: vec3[f64] = smoothstep(dv1, dv2, dv3);
	let sqrtResult1: f32 = sqrt(f1);
	let sqrtResult2: vec3[f32] = sqrt(v1);
	let sqrtResult3: f64 = sqrt(d1);
	let sqrtResult4: vec3[f64] = sqrt(dv1);
	let stepResult1: f32 = step(f1, f2);
	let stepResult2: vec3[f32] = step(v1, v2);
	let stepResult1: f64 = step(d1, d2);
	let stepResult2: vec3[f64] = step(dv1, dv2);
	let truncResult1: f32 = trunc(f1);
	let truncResult2: vec3[f32] = trunc(v1);
	let truncResult3: f64 = trunc(d1);
	let truncResult4: vec3[f64] = trunc(dv1);
}
)");

		ExpectSPIRV(*shaderModule, R"(
%180 = OpLoad %8 %51
%181 = OpExtInst %8 GLSLstd450 FAbs %180
       OpStore %73 %181
%182 = OpLoad %28 %61
%183 = OpExtInst %28 GLSLstd450 FAbs %182
       OpStore %74 %183
%184 = OpLoad %3 %48
%185 = OpExtInst %3 GLSLstd450 FAbs %184
       OpStore %75 %185
%186 = OpLoad %33 %64
%187 = OpExtInst %33 GLSLstd450 FAbs %186
       OpStore %76 %187
%188 = OpLoad %8 %51
%189 = OpExtInst %8 GLSLstd450 Ceil %188
       OpStore %77 %189
%190 = OpLoad %28 %61
%191 = OpExtInst %28 GLSLstd450 Ceil %190
       OpStore %78 %191
%192 = OpLoad %3 %48
%193 = OpExtInst %3 GLSLstd450 Ceil %192
       OpStore %79 %193
%194 = OpLoad %33 %64
%195 = OpExtInst %33 GLSLstd450 Ceil %194
       OpStore %80 %195
%196 = OpLoad %8 %51
%197 = OpLoad %8 %53
%198 = OpLoad %8 %52
%199 = OpExtInst %8 GLSLstd450 FClamp %196 %197 %198
       OpStore %81 %199
%200 = OpLoad %28 %61
%201 = OpLoad %28 %63
%202 = OpLoad %28 %62
%203 = OpExtInst %28 GLSLstd450 FClamp %200 %201 %202
       OpStore %82 %203
%204 = OpLoad %3 %48
%205 = OpLoad %3 %50
%206 = OpLoad %3 %49
%207 = OpExtInst %3 GLSLstd450 FClamp %204 %205 %206
       OpStore %83 %207
%208 = OpLoad %33 %64
%209 = OpLoad %33 %66
%210 = OpLoad %33 %65
%211 = OpExtInst %33 GLSLstd450 FClamp %208 %209 %210
       OpStore %84 %211
%212 = OpLoad %28 %61
%213 = OpLoad %28 %62
%214 = OpExtInst %28 GLSLstd450 Cross %212 %213
       OpStore %85 %214
%215 = OpLoad %33 %64
%216 = OpLoad %33 %65
%217 = OpExtInst %33 GLSLstd450 Cross %215 %216
       OpStore %86 %217
%218 = OpLoad %28 %61
%219 = OpLoad %28 %62
%220 = OpExtInst %8 GLSLstd450 Distance %218 %219
       OpStore %87 %220
%221 = OpLoad %33 %64
%222 = OpLoad %33 %65
%223 = OpExtInst %3 GLSLstd450 Distance %221 %222
       OpStore %88 %223
%224 = OpLoad %28 %61
%225 = OpLoad %28 %62
%226 = OpDot %8 %224 %225
       OpStore %89 %226
%227 = OpLoad %33 %64
%228 = OpLoad %33 %65
%229 = OpDot %3 %227 %228
       OpStore %90 %229
%230 = OpLoad %28 %61
%231 = OpExtInst %28 GLSLstd450 Exp %230
       OpStore %91 %231
%232 = OpLoad %8 %51
%233 = OpExtInst %8 GLSLstd450 Exp %232
       OpStore %92 %233
%234 = OpLoad %28 %61
%235 = OpExtInst %28 GLSLstd450 Exp2 %234
       OpStore %93 %235
%236 = OpLoad %8 %51
%237 = OpExtInst %8 GLSLstd450 Exp2 %236
       OpStore %94 %237
%238 = OpLoad %8 %51
%239 = OpExtInst %8 GLSLstd450 Floor %238
       OpStore %95 %239
%240 = OpLoad %28 %61
%241 = OpExtInst %28 GLSLstd450 Floor %240
       OpStore %96 %241
%242 = OpLoad %3 %48
%243 = OpExtInst %3 GLSLstd450 Floor %242
       OpStore %97 %243
%244 = OpLoad %33 %64
%245 = OpExtInst %33 GLSLstd450 Floor %244
       OpStore %98 %245
%246 = OpLoad %8 %51
%247 = OpExtInst %8 GLSLstd450 Fract %246
       OpStore %99 %247
%248 = OpLoad %28 %61
%249 = OpExtInst %28 GLSLstd450 Fract %248
       OpStore %100 %249
%250 = OpLoad %3 %48
%251 = OpExtInst %3 GLSLstd450 Fract %250
       OpStore %101 %251
%252 = OpLoad %33 %64
%253 = OpExtInst %33 GLSLstd450 Fract %252
       OpStore %102 %253
%254 = OpLoad %8 %51
%255 = OpExtInst %8 GLSLstd450 InverseSqrt %254
       OpStore %103 %255
%256 = OpLoad %28 %61
%257 = OpExtInst %28 GLSLstd450 InverseSqrt %256
       OpStore %104 %257
%258 = OpLoad %3 %48
%259 = OpExtInst %3 GLSLstd450 InverseSqrt %258
       OpStore %105 %259
%260 = OpLoad %33 %64
%261 = OpExtInst %33 GLSLstd450 InverseSqrt %260
       OpStore %106 %261
%262 = OpLoad %28 %61
%263 = OpExtInst %8 GLSLstd450 Length %262
       OpStore %107 %263
%264 = OpLoad %33 %64
%265 = OpExtInst %3 GLSLstd450 Length %264
       OpStore %108 %265
%266 = OpLoad %8 %51
%267 = OpLoad %8 %53
%268 = OpLoad %8 %52
%269 = OpExtInst %8 GLSLstd450 FMix %266 %267 %268
       OpStore %109 %269
%270 = OpLoad %28 %61
%271 = OpLoad %28 %63
%272 = OpLoad %28 %62
%273 = OpExtInst %28 GLSLstd450 FMix %270 %271 %272
       OpStore %110 %273
%274 = OpLoad %3 %48
%275 = OpLoad %3 %50
%276 = OpLoad %3 %49
%277 = OpExtInst %3 GLSLstd450 FMix %274 %275 %276
       OpStore %111 %277
%278 = OpLoad %33 %64
%279 = OpLoad %33 %66
%280 = OpLoad %33 %65
%281 = OpExtInst %33 GLSLstd450 FMix %278 %279 %280
       OpStore %112 %281
%282 = OpLoad %28 %61
%283 = OpExtInst %28 GLSLstd450 Log %282
       OpStore %113 %283
%284 = OpLoad %8 %51
%285 = OpExtInst %8 GLSLstd450 Log %284
       OpStore %114 %285
%286 = OpLoad %28 %61
%287 = OpExtInst %28 GLSLstd450 Log2 %286
       OpStore %115 %287
%288 = OpLoad %8 %51
%289 = OpExtInst %8 GLSLstd450 Log2 %288
       OpStore %116 %289
%290 = OpLoad %8 %51
%291 = OpLoad %8 %52
%292 = OpExtInst %8 GLSLstd450 FMax %290 %291
       OpStore %117 %292
%293 = OpLoad %13 %54
%294 = OpLoad %13 %55
%295 = OpExtInst %13 GLSLstd450 SMax %293 %294
       OpStore %118 %295
%296 = OpLoad %18 %57
%297 = OpLoad %18 %58
%298 = OpExtInst %18 GLSLstd450 UMax %296 %297
       OpStore %119 %298
%299 = OpLoad %28 %61
%300 = OpLoad %28 %62
%301 = OpExtInst %28 GLSLstd450 FMax %299 %300
       OpStore %120 %301
%302 = OpLoad %33 %64
%303 = OpLoad %33 %65
%304 = OpExtInst %33 GLSLstd450 FMax %302 %303
       OpStore %121 %304
%305 = OpLoad %38 %67
%306 = OpLoad %38 %68
%307 = OpExtInst %38 GLSLstd450 SMax %305 %306
       OpStore %122 %307
%308 = OpLoad %43 %70
%309 = OpLoad %43 %71
%310 = OpExtInst %43 GLSLstd450 UMax %308 %309
       OpStore %123 %310
%311 = OpLoad %8 %51
%312 = OpLoad %8 %52
%313 = OpExtInst %8 GLSLstd450 FMin %311 %312
       OpStore %124 %313
%314 = OpLoad %13 %54
%315 = OpLoad %13 %55
%316 = OpExtInst %13 GLSLstd450 SMin %314 %315
       OpStore %125 %316
%317 = OpLoad %18 %57
%318 = OpLoad %18 %58
%319 = OpExtInst %18 GLSLstd450 UMin %317 %318
       OpStore %126 %319
%320 = OpLoad %28 %61
%321 = OpLoad %28 %62
%322 = OpExtInst %28 GLSLstd450 FMin %320 %321
       OpStore %127 %322
%323 = OpLoad %33 %64
%324 = OpLoad %33 %65
%325 = OpExtInst %33 GLSLstd450 FMin %323 %324
       OpStore %128 %325
%326 = OpLoad %38 %67
%327 = OpLoad %38 %68
%328 = OpExtInst %38 GLSLstd450 SMin %326 %327
       OpStore %129 %328
%329 = OpLoad %43 %70
%330 = OpLoad %43 %71
%331 = OpExtInst %43 GLSLstd450 UMin %329 %330
       OpStore %130 %331
%332 = OpLoad %28 %61
%333 = OpExtInst %28 GLSLstd450 Normalize %332
       OpStore %131 %333
%334 = OpLoad %33 %64
%335 = OpExtInst %33 GLSLstd450 Normalize %334
       OpStore %132 %335
%336 = OpLoad %8 %51
%337 = OpLoad %8 %52
%338 = OpExtInst %8 GLSLstd450 Pow %336 %337
       OpStore %133 %338
%339 = OpLoad %28 %61
%340 = OpLoad %28 %62
%341 = OpExtInst %28 GLSLstd450 Pow %339 %340
       OpStore %134 %341
%342 = OpLoad %28 %61
%343 = OpLoad %28 %62
%344 = OpExtInst %28 GLSLstd450 Reflect %342 %343
       OpStore %135 %344
%345 = OpLoad %33 %64
%346 = OpLoad %33 %65
%347 = OpExtInst %33 GLSLstd450 Reflect %345 %346
       OpStore %136 %347
%348 = OpLoad %8 %51
%349 = OpExtInst %8 GLSLstd450 Round %348
       OpStore %137 %349
%350 = OpLoad %28 %61
%351 = OpExtInst %28 GLSLstd450 Round %350
       OpStore %138 %351
%352 = OpLoad %3 %48
%353 = OpExtInst %3 GLSLstd450 Round %352
       OpStore %139 %353
%354 = OpLoad %33 %64
%355 = OpExtInst %33 GLSLstd450 Round %354
       OpStore %140 %355
%356 = OpLoad %8 %51
%357 = OpExtInst %8 GLSLstd450 RoundEven %356
       OpStore %141 %357
%358 = OpLoad %28 %61
%359 = OpExtInst %28 GLSLstd450 RoundEven %358
       OpStore %142 %359
%360 = OpLoad %3 %48
%361 = OpExtInst %3 GLSLstd450 RoundEven %360
       OpStore %143 %361
%362 = OpLoad %33 %64
%363 = OpExtInst %33 GLSLstd450 RoundEven %362
       OpStore %144 %363
%364 = OpLoad %8 %51
%365 = OpExtInst %8 GLSLstd450 FSign %364
       OpStore %145 %365
%366 = OpLoad %13 %54
%367 = OpExtInst %13 GLSLstd450 SSign %366
       OpStore %146 %367
%368 = OpLoad %3 %48
%369 = OpExtInst %3 GLSLstd450 FSign %368
       OpStore %147 %369
%370 = OpLoad %28 %61
%371 = OpExtInst %28 GLSLstd450 FSign %370
       OpStore %148 %371
%372 = OpLoad %33 %64
%373 = OpExtInst %33 GLSLstd450 FSign %372
       OpStore %149 %373
%374 = OpLoad %38 %67
%375 = OpExtInst %38 GLSLstd450 SSign %374
       OpStore %150 %375
%376 = OpLoad %8 %51
%377 = OpLoad %8 %52
%378 = OpLoad %8 %53
%379 = OpExtInst %8 GLSLstd450 SmoothStep %376 %377 %378
       OpStore %151 %379
%380 = OpLoad %28 %61
%381 = OpLoad %28 %62
%382 = OpLoad %28 %63
%383 = OpExtInst %28 GLSLstd450 SmoothStep %380 %381 %382
       OpStore %152 %383
%384 = OpLoad %3 %48
%385 = OpLoad %3 %49
%386 = OpLoad %3 %50
%387 = OpExtInst %3 GLSLstd450 SmoothStep %384 %385 %386
       OpStore %153 %387
%388 = OpLoad %33 %64
%389 = OpLoad %33 %65
%390 = OpLoad %33 %66
%391 = OpExtInst %33 GLSLstd450 SmoothStep %388 %389 %390
       OpStore %154 %391
%392 = OpLoad %8 %51
%393 = OpExtInst %8 GLSLstd450 Sqrt %392
       OpStore %155 %393
%394 = OpLoad %28 %61
%395 = OpExtInst %28 GLSLstd450 Sqrt %394
       OpStore %156 %395
%396 = OpLoad %3 %48
%397 = OpExtInst %3 GLSLstd450 Sqrt %396
       OpStore %157 %397
%398 = OpLoad %33 %64
%399 = OpExtInst %33 GLSLstd450 Sqrt %398
       OpStore %158 %399
%400 = OpLoad %8 %51
%401 = OpLoad %8 %52
%402 = OpExtInst %8 GLSLstd450 Step %400 %401
       OpStore %159 %402
%403 = OpLoad %28 %61
%404 = OpLoad %28 %62
%405 = OpExtInst %28 GLSLstd450 Step %403 %404
       OpStore %160 %405
%406 = OpLoad %3 %48
%407 = OpLoad %3 %49
%408 = OpExtInst %3 GLSLstd450 Step %406 %407
       OpStore %161 %408
%409 = OpLoad %33 %64
%410 = OpLoad %33 %65
%411 = OpExtInst %33 GLSLstd450 Step %409 %410
       OpStore %162 %411
%412 = OpLoad %8 %51
%413 = OpExtInst %8 GLSLstd450 Trunc %412
       OpStore %163 %413
%414 = OpLoad %28 %61
%415 = OpExtInst %28 GLSLstd450 Trunc %414
       OpStore %164 %415
%416 = OpLoad %3 %48
%417 = OpExtInst %3 GLSLstd450 Trunc %416
       OpStore %165 %417
%418 = OpLoad %33 %64
%419 = OpExtInst %33 GLSLstd450 Trunc %418
       OpStore %166 %419
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}
	
	WHEN("testing matrix intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	let m1 = mat4[f32](0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0);
	let m2 = mat2x3[f32](0.0, 1.0, 2.0, 3.0, 4.0, 5.0);
	let m3 = mat3[f64](0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0);
	let m4 = mat3x2[f64](0.0, 1.0, 2.0, 3.0, 4.0, 5.0);

	let inverseResult1 = inverse(m1);
	let inverseResult2 = inverse(m3);
	let transposeResult1 = transpose(m2);
	let transposeResult2 = transpose(m4);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// We need GLSL 4.0 for fp64
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 0;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
void main()
{
	mat4 m1 = mat4(0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0);
	mat2x3 m2 = mat2x3(0.0, 1.0, 2.0, 3.0, 4.0, 5.0);
	dmat3 m3 = dmat3(0.0lf, 1.0lf, 2.0lf, 3.0lf, 4.0lf, 5.0lf, 6.0lf, 7.0lf, 8.0lf);
	dmat3x2 m4 = dmat3x2(0.0lf, 1.0lf, 2.0lf, 3.0lf, 4.0lf, 5.0lf);
	mat4 inverseResult1 = inverse(m1);
	dmat3 inverseResult2 = inverse(m3);
	mat3x2 transposeResult1 = transpose(m2);
	dmat2x3 transposeResult2 = transpose(m4);
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
fn main()
{
	let m1: mat4[f32] = mat4[f32](0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0, 15.0);
	let m2: mat2x3[f32] = mat2x3[f32](0.0, 1.0, 2.0, 3.0, 4.0, 5.0);
	let m3: mat3[f64] = mat3[f64](0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0);
	let m4: mat3x2[f64] = mat3x2[f64](0.0, 1.0, 2.0, 3.0, 4.0, 5.0);
	let inverseResult1: mat4[f32] = inverse(m1);
	let inverseResult2: mat3[f64] = inverse(m3);
	let transposeResult1: mat3x2[f32] = transpose(m2);
	let transposeResult2: mat2x3[f64] = transpose(m4);
}
)");

		ExpectSPIRV(*shaderModule, R"(
       OpCapability Capability(Shader)
       OpCapability Capability(Float64)
 %52 = OpExtInstImport "GLSL.std.450"
       OpMemoryModel AddressingModel(Logical) MemoryModel(GLSL450)
       OpEntryPoint ExecutionModel(Fragment) %53 "main"
       OpExecutionMode %53 ExecutionMode(OriginUpperLeft)
       OpSource SourceLanguage(NZSL) 4198400
       OpSourceExtension "Version: 1.1"
       OpName %53 "main"
  %1 = OpTypeVoid
  %2 = OpTypeFunction %1
  %3 = OpTypeFloat 32
  %4 = OpTypeVector %3 4
  %5 = OpTypeMatrix %4 4
  %6 = OpTypePointer StorageClass(Function) %5
  %7 = OpTypeInt 32 0
  %8 = OpConstant %7 u32(0)
  %9 = OpConstant %3 f32(0)
 %10 = OpConstant %3 f32(1)
 %11 = OpConstant %3 f32(2)
 %12 = OpConstant %3 f32(3)
 %13 = OpConstant %7 u32(1)
 %14 = OpConstant %3 f32(4)
 %15 = OpConstant %3 f32(5)
 %16 = OpConstant %3 f32(6)
 %17 = OpConstant %3 f32(7)
 %18 = OpConstant %7 u32(2)
 %19 = OpConstant %3 f32(8)
 %20 = OpConstant %3 f32(9)
 %21 = OpConstant %3 f32(10)
 %22 = OpConstant %3 f32(11)
 %23 = OpConstant %7 u32(3)
 %24 = OpConstant %3 f32(12)
 %25 = OpConstant %3 f32(13)
 %26 = OpConstant %3 f32(14)
 %27 = OpConstant %3 f32(15)
 %28 = OpTypeVector %3 3
 %29 = OpTypeMatrix %28 2
 %30 = OpTypePointer StorageClass(Function) %29
 %31 = OpTypeFloat 64
 %32 = OpTypeVector %31 3
 %33 = OpTypeMatrix %32 3
 %34 = OpTypePointer StorageClass(Function) %33
 %35 = OpConstant %31 f64(0)
 %36 = OpConstant %31 f64(1)
 %37 = OpConstant %31 f64(2)
 %38 = OpConstant %31 f64(3)
 %39 = OpConstant %31 f64(4)
 %40 = OpConstant %31 f64(5)
 %41 = OpConstant %31 f64(6)
 %42 = OpConstant %31 f64(7)
 %43 = OpConstant %31 f64(8)
 %44 = OpTypeVector %31 2
 %45 = OpTypeMatrix %44 3
 %46 = OpTypePointer StorageClass(Function) %45
 %47 = OpTypeVector %3 2
 %48 = OpTypeMatrix %47 3
 %49 = OpTypePointer StorageClass(Function) %48
 %50 = OpTypeMatrix %32 2
 %51 = OpTypePointer StorageClass(Function) %50
 %69 = OpTypePointer StorageClass(Function) %4
 %79 = OpTypePointer StorageClass(Function) %28
 %85 = OpTypePointer StorageClass(Function) %32
 %93 = OpTypePointer StorageClass(Function) %44
 %53 = OpFunction %1 FunctionControl(0) %2
 %54 = OpLabel
 %55 = OpVariable %6 StorageClass(Function)
 %56 = OpVariable %6 StorageClass(Function)
 %57 = OpVariable %30 StorageClass(Function)
 %58 = OpVariable %30 StorageClass(Function)
 %59 = OpVariable %34 StorageClass(Function)
 %60 = OpVariable %34 StorageClass(Function)
 %61 = OpVariable %46 StorageClass(Function)
 %62 = OpVariable %46 StorageClass(Function)
 %63 = OpVariable %6 StorageClass(Function)
 %64 = OpVariable %34 StorageClass(Function)
 %65 = OpVariable %49 StorageClass(Function)
 %66 = OpVariable %51 StorageClass(Function)
 %67 = OpCompositeConstruct %4 %9 %10 %11 %12
 %68 = OpAccessChain %69 %55 %8
       OpStore %68 %67
 %70 = OpCompositeConstruct %4 %14 %15 %16 %17
 %71 = OpAccessChain %69 %55 %13
       OpStore %71 %70
 %72 = OpCompositeConstruct %4 %19 %20 %21 %22
 %73 = OpAccessChain %69 %55 %18
       OpStore %73 %72
 %74 = OpCompositeConstruct %4 %24 %25 %26 %27
 %75 = OpAccessChain %69 %55 %23
       OpStore %75 %74
 %76 = OpLoad %5 %55
       OpStore %56 %76
 %77 = OpCompositeConstruct %28 %9 %10 %11
 %78 = OpAccessChain %79 %57 %8
       OpStore %78 %77
 %80 = OpCompositeConstruct %28 %12 %14 %15
 %81 = OpAccessChain %79 %57 %13
       OpStore %81 %80
 %82 = OpLoad %29 %57
       OpStore %58 %82
 %83 = OpCompositeConstruct %32 %35 %36 %37
 %84 = OpAccessChain %85 %59 %8
       OpStore %84 %83
 %86 = OpCompositeConstruct %32 %38 %39 %40
 %87 = OpAccessChain %85 %59 %13
       OpStore %87 %86
 %88 = OpCompositeConstruct %32 %41 %42 %43
 %89 = OpAccessChain %85 %59 %18
       OpStore %89 %88
 %90 = OpLoad %33 %59
       OpStore %60 %90
 %91 = OpCompositeConstruct %44 %35 %36
 %92 = OpAccessChain %93 %61 %8
       OpStore %92 %91
 %94 = OpCompositeConstruct %44 %37 %38
 %95 = OpAccessChain %93 %61 %13
       OpStore %95 %94
 %96 = OpCompositeConstruct %44 %39 %40
 %97 = OpAccessChain %93 %61 %18
       OpStore %97 %96
 %98 = OpLoad %45 %61
       OpStore %62 %98
 %99 = OpLoad %5 %56
%100 = OpExtInst %5 GLSLstd450 MatrixInverse %99
       OpStore %63 %100
%101 = OpLoad %33 %60
%102 = OpExtInst %33 GLSLstd450 MatrixInverse %101
       OpStore %64 %102
%103 = OpLoad %29 %58
%104 = OpTranspose %48 %103
       OpStore %65 %104
%105 = OpLoad %45 %62
%106 = OpTranspose %50 %105
       OpStore %66 %106
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing trigonometry intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	let d1: f64 = 42.0;
	let d2: f64 = 1337.0;
	let f1 = 42.0;
	let f2 = 1337.0;
	let v1 = vec3[f32](0.0, 1.0, 2.0);
	let v2 = vec3[f32](2.0, 1.0, 0.0);
	let dv1 = vec3[f64](0.0, 1.0, 2.0);
	let dv2 = vec3[f64](2.0, 1.0, 0.0);

	let acosResult1 = acos(f1);
	let acosResult2 = acos(v1);
	let acoshResult1 = acosh(f1);
	let acoshResult2 = acosh(v1);
	let asinResult1 = asin(f1);
	let asinResult2 = asin(v1);
	let asinhResult1 = asinh(f1);
	let asinhResult2 = asinh(v1);
	let atanResult1 = atan(f1);
	let atanResult2 = atan(v1);
	let atan2Result1 = atan2(f1, f2);
	let atan2Result2 = atan2(v1, v2);
	let atanhResult1 = atanh(f1);
	let atanhResult2 = atanh(v1);
	let cosResult1 = cos(f1);
	let cosResult2 = cos(v1);
	let coshResult1 = cosh(f1);
	let coshResult2 = cosh(v1);
	let deg2radResult1 = deg2rad(f1);
	let deg2radResult2 = deg2rad(v1);
	let rad2degResult1 = rad2deg(f1);
	let rad2degResult2 = rad2deg(v1);
	let sinResult1 = sin(f1);
	let sinResult2 = sin(v1);
	let sinhResult1 = sinh(f1);
	let sinhResult2 = sinh(v1);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// We need GLSL 4.0 for fp64
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 0;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
void main()
{
	double d1 = 42.0lf;
	double d2 = 1337.0lf;
	float f1 = 42.0;
	float f2 = 1337.0;
	vec3 v1 = vec3(0.0, 1.0, 2.0);
	vec3 v2 = vec3(2.0, 1.0, 0.0);
	dvec3 dv1 = dvec3(0.0lf, 1.0lf, 2.0lf);
	dvec3 dv2 = dvec3(2.0lf, 1.0lf, 0.0lf);
	float acosResult1 = acos(f1);
	vec3 acosResult2 = acos(v1);
	float acoshResult1 = acosh(f1);
	vec3 acoshResult2 = acosh(v1);
	float asinResult1 = asin(f1);
	vec3 asinResult2 = asin(v1);
	float asinhResult1 = asinh(f1);
	vec3 asinhResult2 = asinh(v1);
	float atanResult1 = atan(f1);
	vec3 atanResult2 = atan(v1);
	float atan2Result1 = atan(f1, f2);
	vec3 atan2Result2 = atan(v1, v2);
	float atanhResult1 = atanh(f1);
	vec3 atanhResult2 = atanh(v1);
	float cosResult1 = cos(f1);
	vec3 cosResult2 = cos(v1);
	float coshResult1 = cosh(f1);
	vec3 coshResult2 = cosh(v1);
	float deg2radResult1 = radians(f1);
	vec3 deg2radResult2 = radians(v1);
	float rad2degResult1 = degrees(f1);
	vec3 rad2degResult2 = degrees(v1);
	float sinResult1 = sin(f1);
	vec3 sinResult2 = sin(v1);
	float sinhResult1 = sinh(f1);
	vec3 sinhResult2 = sinh(v1);
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
fn main()
{
	let d1: f64 = 42.0;
	let d2: f64 = 1337.0;
	let f1: f32 = 42.0;
	let f2: f32 = 1337.0;
	let v1: vec3[f32] = vec3[f32](0.0, 1.0, 2.0);
	let v2: vec3[f32] = vec3[f32](2.0, 1.0, 0.0);
	let dv1: vec3[f64] = vec3[f64](0.0, 1.0, 2.0);
	let dv2: vec3[f64] = vec3[f64](2.0, 1.0, 0.0);
	let acosResult1: f32 = acos(f1);
	let acosResult2: vec3[f32] = acos(v1);
	let acoshResult1: f32 = acosh(f1);
	let acoshResult2: vec3[f32] = acosh(v1);
	let asinResult1: f32 = asin(f1);
	let asinResult2: vec3[f32] = asin(v1);
	let asinhResult1: f32 = asinh(f1);
	let asinhResult2: vec3[f32] = asinh(v1);
	let atanResult1: f32 = atan(f1);
	let atanResult2: vec3[f32] = atan(v1);
	let atan2Result1: f32 = atan2(f1, f2);
	let atan2Result2: vec3[f32] = atan2(v1, v2);
	let atanhResult1: f32 = atanh(f1);
	let atanhResult2: vec3[f32] = atanh(v1);
	let cosResult1: f32 = cos(f1);
	let cosResult2: vec3[f32] = cos(v1);
	let coshResult1: f32 = cosh(f1);
	let coshResult2: vec3[f32] = cosh(v1);
	let deg2radResult1: f32 = deg2rad(f1);
	let deg2radResult2: vec3[f32] = deg2rad(v1);
	let rad2degResult1: f32 = rad2deg(f1);
	let rad2degResult2: vec3[f32] = rad2deg(v1);
	let sinResult1: f32 = sin(f1);
	let sinResult2: vec3[f32] = sin(v1);
	let sinhResult1: f32 = sinh(f1);
	let sinhResult2: vec3[f32] = sinh(v1);
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %62 = OpLoad %7 %26
 %63 = OpExtInst %7 GLSLstd450 Acos %62
       OpStore %32 %63
 %64 = OpLoad %14 %28
 %65 = OpExtInst %14 GLSLstd450 Acos %64
       OpStore %33 %65
 %66 = OpLoad %7 %26
 %67 = OpExtInst %7 GLSLstd450 Acosh %66
       OpStore %34 %67
 %68 = OpLoad %14 %28
 %69 = OpExtInst %14 GLSLstd450 Acosh %68
       OpStore %35 %69
 %70 = OpLoad %7 %26
 %71 = OpExtInst %7 GLSLstd450 Asinh %70
       OpStore %36 %71
 %72 = OpLoad %14 %28
 %73 = OpExtInst %14 GLSLstd450 Asinh %72
       OpStore %37 %73
 %74 = OpLoad %7 %26
 %75 = OpExtInst %7 GLSLstd450 Asinh %74
       OpStore %38 %75
 %76 = OpLoad %14 %28
 %77 = OpExtInst %14 GLSLstd450 Asinh %76
       OpStore %39 %77
 %78 = OpLoad %7 %26
 %79 = OpExtInst %7 GLSLstd450 Atan %78
       OpStore %40 %79
 %80 = OpLoad %14 %28
 %81 = OpExtInst %14 GLSLstd450 Atan %80
       OpStore %41 %81
 %82 = OpLoad %7 %26
 %83 = OpLoad %7 %27
 %84 = OpExtInst %7 GLSLstd450 Atan2 %82 %83
       OpStore %42 %84
 %85 = OpLoad %14 %28
 %86 = OpLoad %14 %29
 %87 = OpExtInst %14 GLSLstd450 Atan2 %85 %86
       OpStore %43 %87
 %88 = OpLoad %7 %26
 %89 = OpExtInst %7 GLSLstd450 Atanh %88
       OpStore %44 %89
 %90 = OpLoad %14 %28
 %91 = OpExtInst %14 GLSLstd450 Atanh %90
       OpStore %45 %91
 %92 = OpLoad %7 %26
 %93 = OpExtInst %7 GLSLstd450 Cos %92
       OpStore %46 %93
 %94 = OpLoad %14 %28
 %95 = OpExtInst %14 GLSLstd450 Cos %94
       OpStore %47 %95
 %96 = OpLoad %7 %26
 %97 = OpExtInst %7 GLSLstd450 Cosh %96
       OpStore %48 %97
 %98 = OpLoad %14 %28
 %99 = OpExtInst %14 GLSLstd450 Cosh %98
       OpStore %49 %99
%100 = OpLoad %7 %26
%101 = OpExtInst %7 GLSLstd450 Degrees %100
       OpStore %50 %101
%102 = OpLoad %14 %28
%103 = OpExtInst %14 GLSLstd450 Degrees %102
       OpStore %51 %103
%104 = OpLoad %7 %26
%105 = OpExtInst %7 GLSLstd450 Radians %104
       OpStore %52 %105
%106 = OpLoad %14 %28
%107 = OpExtInst %14 GLSLstd450 Radians %106
       OpStore %53 %107
%108 = OpLoad %7 %26
%109 = OpExtInst %7 GLSLstd450 Sin %108
       OpStore %54 %109
%110 = OpLoad %14 %28
%111 = OpExtInst %14 GLSLstd450 Sin %110
       OpStore %55 %111
%112 = OpLoad %7 %26
%113 = OpExtInst %7 GLSLstd450 Sinh %112
       OpStore %56 %113
%114 = OpLoad %14 %28
%115 = OpExtInst %14 GLSLstd450 Sinh %114
       OpStore %57 %115
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing select intrinsic")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	// values don't matter here
	let b1 = false;
	let b2 = true;
	let d1 = f64(4.2);
	let d2 = f64(133.7);
	let f1 = 4.2;
	let f2 = 133.7;
	let i1 = 42;
	let i2 = 1337;
	let u1 = u32(42);
	let u2 = u32(1337);
	let v1 = vec3[f32](0.0, 1.0, 2.0);
	let v2 = vec3[f32](2.0, 1.0, 0.0);
	let bv1 = vec3[bool](true, false, true);
	let bv2 = vec3[bool](false, false, true);
	let dv1 = vec3[f64](0.0, 1.0, 2.0);
	let dv2 = vec3[f64](2.0, 1.0, 0.0);
	let iv1 = vec3[i32](0, 1, 2);
	let iv2 = vec3[i32](2, 1, 0);
	let uv1 = vec3[u32](0, 1, 2);
	let uv2 = vec3[u32](2, 1, 0);

	// Scalar / vector selection
	let result = select(b1, d1, d2);
	let result = select(b2, f1, f2);
	let result = select(b1, i1, i2);
	let result = select(b2, u1, u2);
	let result = select(b1, v1, v2);
	let result = select(b2, bv1, bv2);
	let result = select(b1, dv1, dv2);
	let result = select(b2, iv1, iv2);
	let result = select(b1, uv1, uv2);

	// Component-wise selection
	let result = select(bv1, v1, v2);
	let result = select(bv2, bv1, bv2);
	let result = select(bv1, dv1, dv2);
	let result = select(bv2, iv1, iv2);
	let result = select(bv1, uv1, uv2);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// fp64 requires GLSL 4.3O
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 3;
		glslEnv.glES = false;

		WHEN("GL_EXT_shader_integer_mix is not supported")
		{
			ExpectGLSL(*shaderModule, R"(
void main()
{
	bool b1 = false;
	bool b2 = true;
	double d1 = 4.2lf;
	double d2 = 133.699999999999989lf;
	float f1 = 4.2;
	float f2 = 133.699997;
	int i1 = 42;
	int i2 = 1337;
	uint u1 = 42u;
	uint u2 = 1337u;
	vec3 v1 = vec3(0.0, 1.0, 2.0);
	vec3 v2 = vec3(2.0, 1.0, 0.0);
	bvec3 bv1 = bvec3(true, false, true);
	bvec3 bv2 = bvec3(false, false, true);
	dvec3 dv1 = dvec3(0.0lf, 1.0lf, 2.0lf);
	dvec3 dv2 = dvec3(2.0lf, 1.0lf, 0.0lf);
	ivec3 iv1 = ivec3(0, 1, 2);
	ivec3 iv2 = ivec3(2, 1, 0);
	uvec3 uv1 = uvec3(0u, 1u, 2u);
	uvec3 uv2 = uvec3(2u, 1u, 0u);
	double result = mix(d2, d1, b1);
	float result_2 = mix(f2, f1, b2);
	int result_3 = (b1) ? i1 : i2;
	uint result_4 = (b2) ? u1 : u2;
	vec3 result_5 = mix(v2, v1, bvec3(b1));
	bvec3 result_6 = bvec3((b2) ? bv1.x : bv2.x, (b2) ? bv1.y : bv2.y, (b2) ? bv1.z : bv2.z);
	dvec3 result_7 = mix(dv2, dv1, bvec3(b1));
	ivec3 result_8 = ivec3((b2) ? iv1.x : iv2.x, (b2) ? iv1.y : iv2.y, (b2) ? iv1.z : iv2.z);
	uvec3 result_9 = uvec3((b1) ? uv1.x : uv2.x, (b1) ? uv1.y : uv2.y, (b1) ? uv1.z : uv2.z);
	vec3 result_10 = mix(v2, v1, bv1);
	bvec3 result_11 = bvec3((bv2.x) ? bv1.x : bv2.x, (bv2.y) ? bv1.y : bv2.y, (bv2.z) ? bv1.z : bv2.z);
	dvec3 result_12 = mix(dv2, dv1, bv1);
	ivec3 result_13 = ivec3((bv2.x) ? iv1.x : iv2.x, (bv2.y) ? iv1.y : iv2.y, (bv2.z) ? iv1.z : iv2.z);
	uvec3 result_14 = uvec3((bv1.x) ? uv1.x : uv2.x, (bv1.y) ? uv1.y : uv2.y, (bv1.z) ? uv1.z : uv2.z);
}
)", {}, glslEnv);
		}

		WHEN("GL_EXT_shader_integer_mix is supported")
		{
			glslEnv.extCallback = [](std::string_view ext) { return ext == "GL_EXT_shader_integer_mix"; };

			ExpectGLSL(*shaderModule, R"(
#version 430

// fragment shader - this file was generated by NZSL compiler (Nazara Shading Language)

#extension GL_EXT_shader_integer_mix : require

// header end

void main()
{
	bool b1 = false;
	bool b2 = true;
	double d1 = 4.2lf;
	double d2 = 133.699999999999989lf;
	float f1 = 4.2;
	float f2 = 133.699997;
	int i1 = 42;
	int i2 = 1337;
	uint u1 = 42u;
	uint u2 = 1337u;
	vec3 v1 = vec3(0.0, 1.0, 2.0);
	vec3 v2 = vec3(2.0, 1.0, 0.0);
	bvec3 bv1 = bvec3(true, false, true);
	bvec3 bv2 = bvec3(false, false, true);
	dvec3 dv1 = dvec3(0.0lf, 1.0lf, 2.0lf);
	dvec3 dv2 = dvec3(2.0lf, 1.0lf, 0.0lf);
	ivec3 iv1 = ivec3(0, 1, 2);
	ivec3 iv2 = ivec3(2, 1, 0);
	uvec3 uv1 = uvec3(0u, 1u, 2u);
	uvec3 uv2 = uvec3(2u, 1u, 0u);
	double result = mix(d2, d1, b1);
	float result_2 = mix(f2, f1, b2);
	int result_3 = mix(i2, i1, b1);
	uint result_4 = mix(u2, u1, b2);
	vec3 result_5 = mix(v2, v1, bvec3(b1));
	bvec3 result_6 = mix(bv2, bv1, bvec3(b2));
	dvec3 result_7 = mix(dv2, dv1, bvec3(b1));
	ivec3 result_8 = mix(iv2, iv1, bvec3(b2));
	uvec3 result_9 = mix(uv2, uv1, bvec3(b1));
	vec3 result_10 = mix(v2, v1, bv1);
	bvec3 result_11 = mix(bv2, bv1, bv2);
	dvec3 result_12 = mix(dv2, dv1, bv1);
	ivec3 result_13 = mix(iv2, iv1, bv2);
	uvec3 result_14 = mix(uv2, uv1, bv1);
}
)", {}, glslEnv);
		}
		AND_WHEN("GLSL 4.5 is supported")
		{
			glslEnv.glMajorVersion = 4;
			glslEnv.glMinorVersion = 5;

			ExpectGLSL(*shaderModule, R"(
#version 450

// fragment shader - this file was generated by NZSL compiler (Nazara Shading Language)

// header end

void main()
{
	bool b1 = false;
	bool b2 = true;
	double d1 = 4.2lf;
	double d2 = 133.699999999999989lf;
	float f1 = 4.2;
	float f2 = 133.699997;
	int i1 = 42;
	int i2 = 1337;
	uint u1 = 42u;
	uint u2 = 1337u;
	vec3 v1 = vec3(0.0, 1.0, 2.0);
	vec3 v2 = vec3(2.0, 1.0, 0.0);
	bvec3 bv1 = bvec3(true, false, true);
	bvec3 bv2 = bvec3(false, false, true);
	dvec3 dv1 = dvec3(0.0lf, 1.0lf, 2.0lf);
	dvec3 dv2 = dvec3(2.0lf, 1.0lf, 0.0lf);
	ivec3 iv1 = ivec3(0, 1, 2);
	ivec3 iv2 = ivec3(2, 1, 0);
	uvec3 uv1 = uvec3(0u, 1u, 2u);
	uvec3 uv2 = uvec3(2u, 1u, 0u);
	double result = mix(d2, d1, b1);
	float result_2 = mix(f2, f1, b2);
	int result_3 = mix(i2, i1, b1);
	uint result_4 = mix(u2, u1, b2);
	vec3 result_5 = mix(v2, v1, bvec3(b1));
	bvec3 result_6 = mix(bv2, bv1, bvec3(b2));
	dvec3 result_7 = mix(dv2, dv1, bvec3(b1));
	ivec3 result_8 = mix(iv2, iv1, bvec3(b2));
	uvec3 result_9 = mix(uv2, uv1, bvec3(b1));
	vec3 result_10 = mix(v2, v1, bv1);
	bvec3 result_11 = mix(bv2, bv1, bv2);
	dvec3 result_12 = mix(dv2, dv1, bv1);
	ivec3 result_13 = mix(iv2, iv1, bv2);
	uvec3 result_14 = mix(uv2, uv1, bv1);
}
)", {}, glslEnv);
		}

		ExpectNZSL(*shaderModule, R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	let b1: bool = false;
	let b2: bool = true;
	let d1: f64 = f64(4.2);
	let d2: f64 = f64(133.699999999999989);
	let f1: f32 = 4.2;
	let f2: f32 = 133.699999999999989;
	let i1: i32 = 42;
	let i2: i32 = 1337;
	let u1: u32 = u32(42);
	let u2: u32 = u32(1337);
	let v1: vec3[f32] = vec3[f32](0.0, 1.0, 2.0);
	let v2: vec3[f32] = vec3[f32](2.0, 1.0, 0.0);
	let bv1: vec3[bool] = vec3[bool](true, false, true);
	let bv2: vec3[bool] = vec3[bool](false, false, true);
	let dv1: vec3[f64] = vec3[f64](0.0, 1.0, 2.0);
	let dv2: vec3[f64] = vec3[f64](2.0, 1.0, 0.0);
	let iv1: vec3[i32] = vec3[i32](0, 1, 2);
	let iv2: vec3[i32] = vec3[i32](2, 1, 0);
	let uv1: vec3[u32] = vec3[u32](0, 1, 2);
	let uv2: vec3[u32] = vec3[u32](2, 1, 0);
	let result: f64 = select(b1, d1, d2);
	let result: f32 = select(b2, f1, f2);
	let result: i32 = select(b1, i1, i2);
	let result: u32 = select(b2, u1, u2);
	let result: vec3[f32] = select(b1, v1, v2);
	let result: vec3[bool] = select(b2, bv1, bv2);
	let result: vec3[f64] = select(b1, dv1, dv2);
	let result: vec3[i32] = select(b2, iv1, iv2);
	let result: vec3[u32] = select(b1, uv1, uv2);
	let result: vec3[f32] = select(bv1, v1, v2);
	let result: vec3[bool] = select(bv2, bv1, bv2);
	let result: vec3[f64] = select(bv1, dv1, dv2);
	let result: vec3[i32] = select(bv2, iv1, iv2);
	let result: vec3[u32] = select(bv1, uv1, uv2);
}
)");

		WHEN("Generating with SPIR-V 1.0")
		{
			nzsl::SpirvWriter::Environment env;
			env.spvMajorVersion = 1;
			env.spvMinorVersion = 0;

			ExpectSPIRV(*shaderModule, R"(
 %45 = OpFunction %1 FunctionControl(0) %2
 %46 = OpLabel
 %47 = OpVariable %5 StorageClass(Function)
 %48 = OpVariable %5 StorageClass(Function)
 %49 = OpVariable %9 StorageClass(Function)
 %50 = OpVariable %9 StorageClass(Function)
 %51 = OpVariable %13 StorageClass(Function)
 %52 = OpVariable %13 StorageClass(Function)
 %53 = OpVariable %17 StorageClass(Function)
 %54 = OpVariable %17 StorageClass(Function)
 %55 = OpVariable %21 StorageClass(Function)
 %56 = OpVariable %21 StorageClass(Function)
 %57 = OpVariable %27 StorageClass(Function)
 %58 = OpVariable %27 StorageClass(Function)
 %59 = OpVariable %29 StorageClass(Function)
 %60 = OpVariable %29 StorageClass(Function)
 %61 = OpVariable %34 StorageClass(Function)
 %62 = OpVariable %34 StorageClass(Function)
 %63 = OpVariable %39 StorageClass(Function)
 %64 = OpVariable %39 StorageClass(Function)
 %65 = OpVariable %44 StorageClass(Function)
 %66 = OpVariable %44 StorageClass(Function)
 %67 = OpVariable %9 StorageClass(Function)
 %68 = OpVariable %13 StorageClass(Function)
 %69 = OpVariable %17 StorageClass(Function)
 %70 = OpVariable %21 StorageClass(Function)
 %71 = OpVariable %27 StorageClass(Function)
 %72 = OpVariable %29 StorageClass(Function)
 %73 = OpVariable %34 StorageClass(Function)
 %74 = OpVariable %39 StorageClass(Function)
 %75 = OpVariable %44 StorageClass(Function)
 %76 = OpVariable %27 StorageClass(Function)
 %77 = OpVariable %29 StorageClass(Function)
 %78 = OpVariable %34 StorageClass(Function)
 %79 = OpVariable %39 StorageClass(Function)
 %80 = OpVariable %44 StorageClass(Function)
       OpStore %47 %4
       OpStore %48 %6
       OpStore %49 %8
       OpStore %50 %10
       OpStore %51 %12
       OpStore %52 %14
       OpStore %53 %16
       OpStore %54 %18
       OpStore %55 %20
       OpStore %56 %22
 %81 = OpCompositeConstruct %26 %23 %24 %25
       OpStore %57 %81
 %82 = OpCompositeConstruct %26 %25 %24 %23
       OpStore %58 %82
 %83 = OpCompositeConstruct %28 %6 %4 %6
       OpStore %59 %83
 %84 = OpCompositeConstruct %28 %4 %4 %6
       OpStore %60 %84
 %85 = OpCompositeConstruct %33 %30 %31 %32
       OpStore %61 %85
 %86 = OpCompositeConstruct %33 %32 %31 %30
       OpStore %62 %86
 %87 = OpCompositeConstruct %38 %35 %36 %37
       OpStore %63 %87
 %88 = OpCompositeConstruct %38 %37 %36 %35
       OpStore %64 %88
 %89 = OpCompositeConstruct %43 %40 %41 %42
       OpStore %65 %89
 %90 = OpCompositeConstruct %43 %42 %41 %40
       OpStore %66 %90
 %91 = OpLoad %3 %47
 %92 = OpLoad %7 %49
 %93 = OpLoad %7 %50
 %94 = OpSelect %7 %91 %92 %93
       OpStore %67 %94
 %95 = OpLoad %3 %48
 %96 = OpLoad %11 %51
 %97 = OpLoad %11 %52
 %98 = OpSelect %11 %95 %96 %97
       OpStore %68 %98
 %99 = OpLoad %3 %47
%100 = OpLoad %15 %53
%101 = OpLoad %15 %54
%102 = OpSelect %15 %99 %100 %101
       OpStore %69 %102
%103 = OpLoad %3 %48
%104 = OpLoad %19 %55
%105 = OpLoad %19 %56
%106 = OpSelect %19 %103 %104 %105
       OpStore %70 %106
%107 = OpLoad %3 %47
%108 = OpLoad %26 %57
%109 = OpLoad %26 %58
%110 = OpCompositeConstruct %28 %107 %107 %107
%111 = OpSelect %26 %110 %108 %109
       OpStore %71 %111
%112 = OpLoad %3 %48
%113 = OpLoad %28 %59
%114 = OpLoad %28 %60
%115 = OpCompositeConstruct %28 %112 %112 %112
%116 = OpSelect %28 %115 %113 %114
       OpStore %72 %116
%117 = OpLoad %3 %47
%118 = OpLoad %33 %61
%119 = OpLoad %33 %62
%120 = OpCompositeConstruct %28 %117 %117 %117
%121 = OpSelect %33 %120 %118 %119
       OpStore %73 %121
%122 = OpLoad %3 %48
%123 = OpLoad %38 %63
%124 = OpLoad %38 %64
%125 = OpCompositeConstruct %28 %122 %122 %122
%126 = OpSelect %38 %125 %123 %124
       OpStore %74 %126
%127 = OpLoad %3 %47
%128 = OpLoad %43 %65
%129 = OpLoad %43 %66
%130 = OpCompositeConstruct %28 %127 %127 %127
%131 = OpSelect %43 %130 %128 %129
       OpStore %75 %131
%132 = OpLoad %28 %59
%133 = OpLoad %26 %57
%134 = OpLoad %26 %58
%135 = OpSelect %26 %132 %133 %134
       OpStore %76 %135
%136 = OpLoad %28 %60
%137 = OpLoad %28 %59
%138 = OpLoad %28 %60
%139 = OpSelect %28 %136 %137 %138
       OpStore %77 %139
%140 = OpLoad %28 %59
%141 = OpLoad %33 %61
%142 = OpLoad %33 %62
%143 = OpSelect %33 %140 %141 %142
       OpStore %78 %143
%144 = OpLoad %28 %60
%145 = OpLoad %38 %63
%146 = OpLoad %38 %64
%147 = OpSelect %38 %144 %145 %146
       OpStore %79 %147
%148 = OpLoad %28 %59
%149 = OpLoad %43 %65
%150 = OpLoad %43 %66
%151 = OpSelect %43 %148 %149 %150
       OpStore %80 %151
       OpReturn
       OpFunctionEnd)", {}, env, true);
		}


		WHEN("Generating with SPIR-V 1.4")
		{
			nzsl::SpirvWriter::Environment env;
			env.spvMajorVersion = 1;
			env.spvMinorVersion = 4;

			ExpectSPIRV(*shaderModule, R"(
 %45 = OpFunction %1 FunctionControl(0) %2
 %46 = OpLabel
 %47 = OpVariable %5 StorageClass(Function)
 %48 = OpVariable %5 StorageClass(Function)
 %49 = OpVariable %9 StorageClass(Function)
 %50 = OpVariable %9 StorageClass(Function)
 %51 = OpVariable %13 StorageClass(Function)
 %52 = OpVariable %13 StorageClass(Function)
 %53 = OpVariable %17 StorageClass(Function)
 %54 = OpVariable %17 StorageClass(Function)
 %55 = OpVariable %21 StorageClass(Function)
 %56 = OpVariable %21 StorageClass(Function)
 %57 = OpVariable %27 StorageClass(Function)
 %58 = OpVariable %27 StorageClass(Function)
 %59 = OpVariable %29 StorageClass(Function)
 %60 = OpVariable %29 StorageClass(Function)
 %61 = OpVariable %34 StorageClass(Function)
 %62 = OpVariable %34 StorageClass(Function)
 %63 = OpVariable %39 StorageClass(Function)
 %64 = OpVariable %39 StorageClass(Function)
 %65 = OpVariable %44 StorageClass(Function)
 %66 = OpVariable %44 StorageClass(Function)
 %67 = OpVariable %9 StorageClass(Function)
 %68 = OpVariable %13 StorageClass(Function)
 %69 = OpVariable %17 StorageClass(Function)
 %70 = OpVariable %21 StorageClass(Function)
 %71 = OpVariable %27 StorageClass(Function)
 %72 = OpVariable %29 StorageClass(Function)
 %73 = OpVariable %34 StorageClass(Function)
 %74 = OpVariable %39 StorageClass(Function)
 %75 = OpVariable %44 StorageClass(Function)
 %76 = OpVariable %27 StorageClass(Function)
 %77 = OpVariable %29 StorageClass(Function)
 %78 = OpVariable %34 StorageClass(Function)
 %79 = OpVariable %39 StorageClass(Function)
 %80 = OpVariable %44 StorageClass(Function)
       OpStore %47 %4
       OpStore %48 %6
       OpStore %49 %8
       OpStore %50 %10
       OpStore %51 %12
       OpStore %52 %14
       OpStore %53 %16
       OpStore %54 %18
       OpStore %55 %20
       OpStore %56 %22
 %81 = OpCompositeConstruct %26 %23 %24 %25
       OpStore %57 %81
 %82 = OpCompositeConstruct %26 %25 %24 %23
       OpStore %58 %82
 %83 = OpCompositeConstruct %28 %6 %4 %6
       OpStore %59 %83
 %84 = OpCompositeConstruct %28 %4 %4 %6
       OpStore %60 %84
 %85 = OpCompositeConstruct %33 %30 %31 %32
       OpStore %61 %85
 %86 = OpCompositeConstruct %33 %32 %31 %30
       OpStore %62 %86
 %87 = OpCompositeConstruct %38 %35 %36 %37
       OpStore %63 %87
 %88 = OpCompositeConstruct %38 %37 %36 %35
       OpStore %64 %88
 %89 = OpCompositeConstruct %43 %40 %41 %42
       OpStore %65 %89
 %90 = OpCompositeConstruct %43 %42 %41 %40
       OpStore %66 %90
 %91 = OpLoad %3 %47
 %92 = OpLoad %7 %49
 %93 = OpLoad %7 %50
 %94 = OpSelect %7 %91 %92 %93
       OpStore %67 %94
 %95 = OpLoad %3 %48
 %96 = OpLoad %11 %51
 %97 = OpLoad %11 %52
 %98 = OpSelect %11 %95 %96 %97
       OpStore %68 %98
 %99 = OpLoad %3 %47
%100 = OpLoad %15 %53
%101 = OpLoad %15 %54
%102 = OpSelect %15 %99 %100 %101
       OpStore %69 %102
%103 = OpLoad %3 %48
%104 = OpLoad %19 %55
%105 = OpLoad %19 %56
%106 = OpSelect %19 %103 %104 %105
       OpStore %70 %106
%107 = OpLoad %3 %47
%108 = OpLoad %26 %57
%109 = OpLoad %26 %58
%110 = OpSelect %26 %107 %108 %109
       OpStore %71 %110
%111 = OpLoad %3 %48
%112 = OpLoad %28 %59
%113 = OpLoad %28 %60
%114 = OpSelect %28 %111 %112 %113
       OpStore %72 %114
%115 = OpLoad %3 %47
%116 = OpLoad %33 %61
%117 = OpLoad %33 %62
%118 = OpSelect %33 %115 %116 %117
       OpStore %73 %118
%119 = OpLoad %3 %48
%120 = OpLoad %38 %63
%121 = OpLoad %38 %64
%122 = OpSelect %38 %119 %120 %121
       OpStore %74 %122
%123 = OpLoad %3 %47
%124 = OpLoad %43 %65
%125 = OpLoad %43 %66
%126 = OpSelect %43 %123 %124 %125
       OpStore %75 %126
%127 = OpLoad %28 %59
%128 = OpLoad %26 %57
%129 = OpLoad %26 %58
%130 = OpSelect %26 %127 %128 %129
       OpStore %76 %130
%131 = OpLoad %28 %60
%132 = OpLoad %28 %59
%133 = OpLoad %28 %60
%134 = OpSelect %28 %131 %132 %133
       OpStore %77 %134
%135 = OpLoad %28 %59
%136 = OpLoad %33 %61
%137 = OpLoad %33 %62
%138 = OpSelect %33 %135 %136 %137
       OpStore %78 %138
%139 = OpLoad %28 %60
%140 = OpLoad %38 %63
%141 = OpLoad %38 %64
%142 = OpSelect %38 %139 %140 %141
       OpStore %79 %142
%143 = OpLoad %28 %59
%144 = OpLoad %43 %65
%145 = OpLoad %43 %66
%146 = OpSelect %43 %143 %144 %145
       OpStore %80 %146
       OpReturn
       OpFunctionEnd)", {}, env, true);
		}
	}

	WHEN("testing all/any/not intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

[entry(frag)]
fn main()
{
	let x = vec3(true, false, false);

	let r = all(x);
	let r = any(x);
	let r = not(x);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
void main()
{
	bvec3 x = bvec3(true, false, false);
	bool r = all(x);
	bool r_2 = any(x);
	bvec3 r_3 = not(x);
}
)");

		ExpectNZSL(*shaderModule, R"(
[entry(frag)]
fn main()
{
	let x: vec3[bool] = vec3[bool](true, false, false);
	let r: bool = all(x);
	let r: bool = any(x);
	let r: vec3[bool] = not(x);
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeBool
 %4 = OpConstantTrue %3
 %5 = OpConstantFalse %3
 %6 = OpTypeVector %3 3
 %7 = OpTypePointer StorageClass(Function) %6
 %8 = OpTypePointer StorageClass(Function) %3
 %9 = OpFunction %1 FunctionControl(0) %2
%10 = OpLabel
%11 = OpVariable %7 StorageClass(Function)
%12 = OpVariable %8 StorageClass(Function)
%13 = OpVariable %8 StorageClass(Function)
%14 = OpVariable %7 StorageClass(Function)
%15 = OpCompositeConstruct %6 %4 %5 %5
      OpStore %11 %15
%16 = OpLoad %6 %11
%17 = OpAll %3 %16
      OpStore %12 %17
%18 = OpLoad %6 %11
%19 = OpAny %3 %18
      OpStore %13 %19
%20 = OpLoad %6 %11
%21 = OpLogicalNot %6 %20
      OpStore %14 %21
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing isinf/isnan intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

[entry(frag)]
fn main()
{
	let x = vec3(1.0, 2.0, 3.0);

	let r = isinf(x);
	let r = isnan(x);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
void main()
{
	vec3 x = vec3(1.0, 2.0, 3.0);
	bvec3 r = isinf(x);
	bvec3 r_2 = isnan(x);
}
)");

		ExpectNZSL(*shaderModule, R"(
[entry(frag)]
fn main()
{
	let x: vec3[f32] = vec3(1.0, 2.0, 3.0);
	let r: vec3[bool] = isinf(x);
	let r: vec3[bool] = isnan(x);
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeFloat 32
 %4 = OpTypeVector %3 3
 %5 = OpConstant %3 f32(1)
 %6 = OpConstant %3 f32(2)
 %7 = OpConstant %3 f32(3)
 %8 = OpConstantComposite %4 %5 %6 %7
 %9 = OpTypePointer StorageClass(Function) %4
%10 = OpTypeBool
%11 = OpTypeVector %10 3
%12 = OpTypePointer StorageClass(Function) %11
%13 = OpFunction %1 FunctionControl(0) %2
%14 = OpLabel
%15 = OpVariable %9 StorageClass(Function)
%16 = OpVariable %12 StorageClass(Function)
%17 = OpVariable %12 StorageClass(Function)
      OpStore %15 %8
%18 = OpLoad %4 %15
%19 = OpIsInf %11 %18
      OpStore %16 %19
%20 = OpLoad %4 %15
%21 = OpIsNan %11 %20
      OpStore %17 %21
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing derivate intrinsics")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
module;

struct Input
{
	normal: vec3[f32]
}

[entry(frag)]
fn main(input: Input)
{
	let x = ddx(input.normal);
	let x = ddxcoarse(input.normal.x);
	let x = ddxfine(input.normal.xy);

	let y = ddy(input.normal);
	let y = ddycoarse(input.normal.x);
	let y = ddyfine(input.normal.xy);

	let w = fwidth(input.normal);
	let w = fwidthcoarse(input.normal.x);
	let w = fwidthfine(input.normal.xy);
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// coarse derivatives requires GLSL 4.5
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 5;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
void main()
{
	Input input_;
	input_.normal = _nzslInnormal;

	vec3 x = dFdx(input_.normal);
	float x_2 = dFdxCoarse(input_.normal.x);
	vec2 x_3 = dFdxFine(input_.normal.xy);
	vec3 y = dFdy(input_.normal);
	float y_2 = dFdyCoarse(input_.normal.x);
	vec2 y_3 = dFdyFine(input_.normal.xy);
	vec3 w = fwidth(input_.normal);
	float w_2 = fwidthCoarse(input_.normal.x);
	vec2 w_3 = fwidthFine(input_.normal.xy);
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
[entry(frag)]
fn main(input: Input)
{
	let x: vec3[f32] = ddx(input.normal);
	let x: f32 = ddxcoarse(input.normal.x);
	let x: vec2[f32] = ddxfine(input.normal.xy);
	let y: vec3[f32] = ddy(input.normal);
	let y: f32 = ddycoarse(input.normal.x);
	let y: vec2[f32] = ddyfine(input.normal.xy);
	let w: vec3[f32] = fwidth(input.normal);
	let w: f32 = fwidthcoarse(input.normal.x);
	let w: vec2[f32] = fwidthfine(input.normal.xy);
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeFloat 32
 %4 = OpTypeVector %3 3
 %5 = OpTypeStruct %4
 %6 = OpTypePointer StorageClass(Function) %5
 %7 = OpTypeInt 32 1
 %8 = OpConstant %7 i32(0)
 %9 = OpTypePointer StorageClass(Function) %4
%10 = OpTypePointer StorageClass(Function) %3
%11 = OpConstant %7 i32(1)
%12 = OpTypeVector %3 2
%13 = OpTypePointer StorageClass(Function) %12
%14 = OpFunction %1 FunctionControl(0) %2
%15 = OpLabel
%16 = OpVariable %9 StorageClass(Function)
%17 = OpVariable %10 StorageClass(Function)
%18 = OpVariable %13 StorageClass(Function)
%19 = OpVariable %9 StorageClass(Function)
%20 = OpVariable %10 StorageClass(Function)
%21 = OpVariable %13 StorageClass(Function)
%22 = OpVariable %9 StorageClass(Function)
%23 = OpVariable %10 StorageClass(Function)
%24 = OpVariable %13 StorageClass(Function)
%25 = OpVariable %6 StorageClass(Function)
%26 = OpAccessChain %9 %25 %8
%27 = OpLoad %4 %26
%28 = OpDPdx %4 %27
      OpStore %16 %28
%29 = OpAccessChain %9 %25 %8
%30 = OpLoad %4 %29
%31 = OpCompositeExtract %3 %30 0
%32 = OpDPdxCoarse %3 %31
      OpStore %17 %32
%33 = OpAccessChain %9 %25 %8
%34 = OpLoad %4 %33
%35 = OpVectorShuffle %12 %34 %34 0 1
%36 = OpDPdxFine %12 %35
      OpStore %18 %36
%37 = OpAccessChain %9 %25 %8
%38 = OpLoad %4 %37
%39 = OpDPdy %4 %38
      OpStore %19 %39
%40 = OpAccessChain %9 %25 %8
%41 = OpLoad %4 %40
%42 = OpCompositeExtract %3 %41 0
%43 = OpDPdyCoarse %3 %42
      OpStore %20 %43
%44 = OpAccessChain %9 %25 %8
%45 = OpLoad %4 %44
%46 = OpVectorShuffle %12 %45 %45 0 1
%47 = OpDPdyFine %12 %46
      OpStore %21 %47
%48 = OpAccessChain %9 %25 %8
%49 = OpLoad %4 %48
%50 = OpFwidth %4 %49
      OpStore %22 %50
%51 = OpAccessChain %9 %25 %8
%52 = OpLoad %4 %51
%53 = OpCompositeExtract %3 %52 0
%54 = OpFwidthCoarse %3 %53
      OpStore %23 %54
%55 = OpAccessChain %9 %25 %8
%56 = OpLoad %4 %55
%57 = OpVectorShuffle %12 %56 %56 0 1
%58 = OpFwidthFine %12 %57
      OpStore %24 %58
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing clamp01 intrinsic")
	{
		std::string_view nzslSource = R"(
[nzsl_version("1.1")]
[feature(float64)]
module;

[entry(frag)]
fn main()
{
	// values don't matter here
	let d: f64 = 4.2;
	let f: f32 = -1.0;

	let dv2 = vec2[f64](0.5, 1.0);
	let dv3 = vec3[f64](0.5, 1.0, -1.02);
	let dv4 = vec4[f64](0.5, 1.0, -1.02, 0.3);

	let fv2 = vec2[f32](0.5, 1.0);
	let fv3 = vec3[f32](0.5, 1.0, -1.02);
	let fv4 = vec4[f32](0.5, 1.0, -1.02, 0.3);

	let result = clamp01(d);
	let result = clamp01(f);
	let result = clamp01(dv2);
	let result = clamp01(dv3);
	let result = clamp01(dv4);
	let result = clamp01(fv2);
	let result = clamp01(fv3);
	let result = clamp01(fv4);

	// literal tests
	let result = clamp01(0.5);
	let result = clamp01(vec2(0.1, 0.2));
	let result = clamp01(vec3(-1.0, 0.0, 2.0));
	let result = clamp01(vec4(-1.0, 0.0, 2.0, 0.5));
}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		// We need GLSL 4.0 for fp64
		nzsl::GlslWriter::Environment glslEnv;
		glslEnv.glMajorVersion = 4;
		glslEnv.glMinorVersion = 0;
		glslEnv.glES = false;

		ExpectGLSL(*shaderModule, R"(
void main()
{
	double d = 4.2lf;
	float f = -1.0;
	dvec2 dv2 = dvec2(0.5lf, 1.0lf);
	dvec3 dv3 = dvec3(0.5lf, 1.0lf, -1.02lf);
	dvec4 dv4 = dvec4(0.5lf, 1.0lf, -1.02lf, 0.3lf);
	vec2 fv2 = vec2(0.5, 1.0);
	vec3 fv3 = vec3(0.5, 1.0, -1.02);
	vec4 fv4 = vec4(0.5, 1.0, -1.02, 0.3);
	double result = clamp(d, 0.0lf, 1.0lf);
	float result_2 = clamp(f, 0.0, 1.0);
	dvec2 result_3 = clamp(dv2, dvec2(0.0lf, 0.0lf), dvec2(1.0lf, 1.0lf));
	dvec3 result_4 = clamp(dv3, dvec3(0.0lf, 0.0lf, 0.0lf), dvec3(1.0lf, 1.0lf, 1.0lf));
	dvec4 result_5 = clamp(dv4, dvec4(0.0lf, 0.0lf, 0.0lf, 0.0lf), dvec4(1.0lf, 1.0lf, 1.0lf, 1.0lf));
	vec2 result_6 = clamp(fv2, vec2(0.0, 0.0), vec2(1.0, 1.0));
	vec3 result_7 = clamp(fv3, vec3(0.0, 0.0, 0.0), vec3(1.0, 1.0, 1.0));
	vec4 result_8 = clamp(fv4, vec4(0.0, 0.0, 0.0, 0.0), vec4(1.0, 1.0, 1.0, 1.0));
	float result_9 = clamp(0.5, 0.0, 1.0);
	vec2 result_10 = clamp(vec2(0.1, 0.2), vec2(0.0, 0.0), vec2(1.0, 1.0));
	vec3 result_11 = clamp(vec3(-1.0, 0.0, 2.0), vec3(0.0, 0.0, 0.0), vec3(1.0, 1.0, 1.0));
	vec4 result_12 = clamp(vec4(-1.0, 0.0, 2.0, 0.5), vec4(0.0, 0.0, 0.0, 0.0), vec4(1.0, 1.0, 1.0, 1.0));
}
)", {}, glslEnv);

		ExpectNZSL(*shaderModule, R"(
[entry(frag)]
fn main()
{
	let d: f64 = 4.2;
	let f: f32 = -1.0;
	let dv2: vec2[f64] = vec2[f64](0.5, 1.0);
	let dv3: vec3[f64] = vec3[f64](0.5, 1.0, -1.02);
	let dv4: vec4[f64] = vec4[f64](0.5, 1.0, -1.02, 0.3);
	let fv2: vec2[f32] = vec2[f32](0.5, 1.0);
	let fv3: vec3[f32] = vec3[f32](0.5, 1.0, -1.02);
	let fv4: vec4[f32] = vec4[f32](0.5, 1.0, -1.02, 0.3);
	let result: f64 = clamp01(d);
	let result: f32 = clamp01(f);
	let result: vec2[f64] = clamp01(dv2);
	let result: vec3[f64] = clamp01(dv3);
	let result: vec4[f64] = clamp01(dv4);
	let result: vec2[f32] = clamp01(fv2);
	let result: vec3[f32] = clamp01(fv3);
	let result: vec4[f32] = clamp01(fv4);
	let result: f32 = clamp01(0.5);
	let result: vec2[f32] = clamp01(vec2(0.1, 0.2));
	let result: vec3[f32] = clamp01(vec3(-1.0, 0.0, 2.0));
	let result: vec4[f32] = clamp01(vec4(-1.0, 0.0, 2.0, 0.5));
}
)");

		ExpectSPIRV(*shaderModule, R"(
 %1 = OpTypeVoid
 %2 = OpTypeFunction %1
 %3 = OpTypeFloat 64
 %4 = OpConstant %3 f64(4.2)
 %5 = OpTypePointer StorageClass(Function) %3
 %6 = OpTypeFloat 32
 %7 = OpConstant %6 f32(-1)
 %8 = OpTypePointer StorageClass(Function) %6
 %9 = OpConstant %3 f64(0.5)
%10 = OpConstant %3 f64(1)
%11 = OpTypeVector %3 2
%12 = OpTypePointer StorageClass(Function) %11
%13 = OpConstant %3 f64(-1.02)
%14 = OpTypeVector %3 3
%15 = OpTypePointer StorageClass(Function) %14
%16 = OpConstant %3 f64(0.3)
%17 = OpTypeVector %3 4
%18 = OpTypePointer StorageClass(Function) %17
%19 = OpConstant %6 f32(0.5)
%20 = OpConstant %6 f32(1)
%21 = OpTypeVector %6 2
%22 = OpTypePointer StorageClass(Function) %21
%23 = OpConstant %6 f32(-1.02)
%24 = OpTypeVector %6 3
%25 = OpTypePointer StorageClass(Function) %24
%26 = OpConstant %6 f32(0.3)
%27 = OpTypeVector %6 4
%28 = OpTypePointer StorageClass(Function) %27
%29 = OpConstant %3 f64(0)
%30 = OpConstant %6 f32(0)
%31 = OpConstantComposite %11 %29 %29
%32 = OpConstantComposite %11 %10 %10
%33 = OpConstantComposite %14 %29 %29 %29
%34 = OpConstantComposite %14 %10 %10 %10
%35 = OpConstantComposite %17 %29 %29 %29 %29
%36 = OpConstantComposite %17 %10 %10 %10 %10
%37 = OpConstantComposite %21 %30 %30
%38 = OpConstantComposite %21 %20 %20
%39 = OpConstantComposite %24 %30 %30 %30
%40 = OpConstantComposite %24 %20 %20 %20
%41 = OpConstantComposite %27 %30 %30 %30 %30
%42 = OpConstantComposite %27 %20 %20 %20 %20
%43 = OpConstant %6 f32(0.1)
%44 = OpConstant %6 f32(0.2)
%45 = OpConstantComposite %21 %43 %44
%46 = OpConstant %6 f32(2)
%47 = OpConstantComposite %24 %7 %30 %46
%48 = OpConstantComposite %27 %7 %30 %46 %19
%50 = OpFunction %1 FunctionControl(0) %2
%51 = OpLabel
%52 = OpVariable %5 StorageClass(Function)
%53 = OpVariable %8 StorageClass(Function)
%54 = OpVariable %12 StorageClass(Function)
%55 = OpVariable %15 StorageClass(Function)
%56 = OpVariable %18 StorageClass(Function)
%57 = OpVariable %22 StorageClass(Function)
%58 = OpVariable %25 StorageClass(Function)
%59 = OpVariable %28 StorageClass(Function)
%60 = OpVariable %5 StorageClass(Function)
%61 = OpVariable %8 StorageClass(Function)
%62 = OpVariable %12 StorageClass(Function)
%63 = OpVariable %15 StorageClass(Function)
%64 = OpVariable %18 StorageClass(Function)
%65 = OpVariable %22 StorageClass(Function)
%66 = OpVariable %25 StorageClass(Function)
%67 = OpVariable %28 StorageClass(Function)
%68 = OpVariable %8 StorageClass(Function)
%69 = OpVariable %22 StorageClass(Function)
%70 = OpVariable %25 StorageClass(Function)
%71 = OpVariable %28 StorageClass(Function)
      OpStore %52 %4
      OpStore %53 %7
%72 = OpCompositeConstruct %11 %9 %10
      OpStore %54 %72
%73 = OpCompositeConstruct %14 %9 %10 %13
      OpStore %55 %73
%74 = OpCompositeConstruct %17 %9 %10 %13 %16
      OpStore %56 %74
%75 = OpCompositeConstruct %21 %19 %20
      OpStore %57 %75
%76 = OpCompositeConstruct %24 %19 %20 %23
      OpStore %58 %76
%77 = OpCompositeConstruct %27 %19 %20 %23 %26
      OpStore %59 %77
%78 = OpLoad %3 %52
%79 = OpExtInst %3 GLSLstd450 FClamp %78 %29 %10
      OpStore %60 %79
%80 = OpLoad %6 %53
%81 = OpExtInst %6 GLSLstd450 FClamp %80 %30 %20
      OpStore %61 %81
%82 = OpLoad %11 %54
%83 = OpExtInst %11 GLSLstd450 FClamp %82 %31 %32
      OpStore %62 %83
%84 = OpLoad %14 %55
%85 = OpExtInst %14 GLSLstd450 FClamp %84 %33 %34
      OpStore %63 %85
%86 = OpLoad %17 %56
%87 = OpExtInst %17 GLSLstd450 FClamp %86 %35 %36
      OpStore %64 %87
%88 = OpLoad %21 %57
%89 = OpExtInst %21 GLSLstd450 FClamp %88 %37 %38
      OpStore %65 %89
%90 = OpLoad %24 %58
%91 = OpExtInst %24 GLSLstd450 FClamp %90 %39 %40
      OpStore %66 %91
%92 = OpLoad %27 %59
%93 = OpExtInst %27 GLSLstd450 FClamp %92 %41 %42
      OpStore %67 %93
%94 = OpExtInst %6 GLSLstd450 FClamp %19 %30 %20
      OpStore %68 %94
%95 = OpExtInst %21 GLSLstd450 FClamp %45 %37 %38
      OpStore %69 %95
%96 = OpExtInst %24 GLSLstd450 FClamp %47 %39 %40
      OpStore %70 %96
%97 = OpExtInst %27 GLSLstd450 FClamp %48 %41 %42
      OpStore %71 %97
      OpReturn
      OpFunctionEnd)", {}, {}, true);
	}

	WHEN("testing bitcast intrinsic")
	{
		std::string_view nzslSource = R"(
[nzsl("1.2")]
module;

[entry(frag)]
fn main()
{
	let f: f32 = 1.0;
	let i: i32 = 1;
	let u: u32 = 1;

	let f2f = bitcast[f32](f);
	let f2i = bitcast[i32](f);
	let f2u = bitcast[u32](f);

	let i2f = bitcast[f32](i);
	let i2i = bitcast[i32](i);
	let i2u = bitcast[u32](i);

	let u2f = bitcast[f32](u);
	let u2i = bitcast[i32](u);
	let u2u = bitcast[u32](u);

	let vf = vec2(f, f);
	let vi = vec3(i, i, i);
	let vu = vec4(u, u, u, u);
	
	let f2f = bitcast[f32](vf);
	let f2i = bitcast[i32](vf);
	let f2u = bitcast[u32](vf);

	let i2f = bitcast[f32](vi);
	let i2i = bitcast[i32](vi);
	let i2u = bitcast[u32](vi);

	let u2f = bitcast[f32](vu);
	let u2i = bitcast[i32](vu);
	let u2u = bitcast[u32](vu);

}
)";

		nzsl::Ast::ModulePtr shaderModule = nzsl::Parse(nzslSource);
		ResolveModule(*shaderModule);

		ExpectGLSL(*shaderModule, R"(
void main()
{
	float f = 1.0;
	int i = 1;
	uint u = 1u;
	float f2f = f;
	int f2i = floatBitsToInt(f);
	uint f2u = floatBitsToUint(f);
	float i2f = intBitsToFloat(i);
	int i2i = i;
	uint i2u = uint(i);
	float u2f = uintBitsToFloat(u);
	int u2i = int(u);
	uint u2u = u;
	vec2 vf = vec2(f, f);
	ivec3 vi = ivec3(i, i, i);
	uvec4 vu = uvec4(u, u, u, u);
	vec2 f2f_2 = vf;
	ivec2 f2i_2 = floatBitsToInt(vf);
	uvec2 f2u_2 = floatBitsToUint(vf);
	vec3 i2f_2 = intBitsToFloat(vi);
	ivec3 i2i_2 = vi;
	uvec3 i2u_2 = uvec3(vi);
	vec4 u2f_2 = uintBitsToFloat(vu);
	ivec4 u2i_2 = ivec4(vu);
	uvec4 u2u_2 = vu;
}
)");

		ExpectNZSL(*shaderModule, R"(
[entry(frag)]
fn main()
{
	let f: f32 = 1.0;
	let i: i32 = 1;
	let u: u32 = 1;
	let f2f: f32 = bitcast[f32](f);
	let f2i: i32 = bitcast[i32](f);
	let f2u: u32 = bitcast[u32](f);
	let i2f: f32 = bitcast[f32](i);
	let i2i: i32 = bitcast[i32](i);
	let i2u: u32 = bitcast[u32](i);
	let u2f: f32 = bitcast[f32](u);
	let u2i: i32 = bitcast[i32](u);
	let u2u: u32 = bitcast[u32](u);
	let vf: vec2[f32] = vec2[f32](f, f);
	let vi: vec3[i32] = vec3[i32](i, i, i);
	let vu: vec4[u32] = vec4[u32](u, u, u, u);
	let f2f: vec2[f32] = bitcast[f32](vf);
	let f2i: vec2[i32] = bitcast[i32](vf);
	let f2u: vec2[u32] = bitcast[u32](vf);
	let i2f: vec3[f32] = bitcast[f32](vi);
	let i2i: vec3[i32] = bitcast[i32](vi);
	let i2u: vec3[u32] = bitcast[u32](vi);
	let u2f: vec4[f32] = bitcast[f32](vu);
	let u2i: vec4[i32] = bitcast[i32](vu);
	let u2u: vec4[u32] = bitcast[u32](vu);
}
)");

		ExpectSPIRV(*shaderModule, R"(
  %1 = OpTypeVoid
  %2 = OpTypeFunction %1
  %3 = OpTypeFloat 32
  %4 = OpConstant %3 f32(1)
  %5 = OpTypePointer StorageClass(Function) %3
  %6 = OpTypeInt 32 1
  %7 = OpConstant %6 i32(1)
  %8 = OpTypePointer StorageClass(Function) %6
  %9 = OpTypeInt 32 0
 %10 = OpConstant %9 u32(1)
 %11 = OpTypePointer StorageClass(Function) %9
 %12 = OpTypeVector %3 2
 %13 = OpTypePointer StorageClass(Function) %12
 %14 = OpTypeVector %6 3
 %15 = OpTypePointer StorageClass(Function) %14
 %16 = OpTypeVector %9 4
 %17 = OpTypePointer StorageClass(Function) %16
 %18 = OpTypeVector %6 2
 %19 = OpTypePointer StorageClass(Function) %18
 %20 = OpTypeVector %9 2
 %21 = OpTypePointer StorageClass(Function) %20
 %22 = OpTypeVector %3 3
 %23 = OpTypePointer StorageClass(Function) %22
 %24 = OpTypeVector %9 3
 %25 = OpTypePointer StorageClass(Function) %24
 %26 = OpTypeVector %3 4
 %27 = OpTypePointer StorageClass(Function) %26
 %28 = OpTypeVector %6 4
 %29 = OpTypePointer StorageClass(Function) %28
 %30 = OpFunction %1 FunctionControl(0) %2
 %31 = OpLabel
 %32 = OpVariable %5 StorageClass(Function)
 %33 = OpVariable %8 StorageClass(Function)
 %34 = OpVariable %11 StorageClass(Function)
 %35 = OpVariable %5 StorageClass(Function)
 %36 = OpVariable %8 StorageClass(Function)
 %37 = OpVariable %11 StorageClass(Function)
 %38 = OpVariable %5 StorageClass(Function)
 %39 = OpVariable %8 StorageClass(Function)
 %40 = OpVariable %11 StorageClass(Function)
 %41 = OpVariable %5 StorageClass(Function)
 %42 = OpVariable %8 StorageClass(Function)
 %43 = OpVariable %11 StorageClass(Function)
 %44 = OpVariable %13 StorageClass(Function)
 %45 = OpVariable %15 StorageClass(Function)
 %46 = OpVariable %17 StorageClass(Function)
 %47 = OpVariable %13 StorageClass(Function)
 %48 = OpVariable %19 StorageClass(Function)
 %49 = OpVariable %21 StorageClass(Function)
 %50 = OpVariable %23 StorageClass(Function)
 %51 = OpVariable %15 StorageClass(Function)
 %52 = OpVariable %25 StorageClass(Function)
 %53 = OpVariable %27 StorageClass(Function)
 %54 = OpVariable %29 StorageClass(Function)
 %55 = OpVariable %17 StorageClass(Function)
       OpStore %32 %4
       OpStore %33 %7
       OpStore %34 %10
 %56 = OpLoad %3 %32
 %57 = OpBitcast %3 %56
       OpStore %35 %57
 %58 = OpLoad %3 %32
 %59 = OpBitcast %6 %58
       OpStore %36 %59
 %60 = OpLoad %3 %32
 %61 = OpBitcast %9 %60
       OpStore %37 %61
 %62 = OpLoad %6 %33
 %63 = OpBitcast %3 %62
       OpStore %38 %63
 %64 = OpLoad %6 %33
 %65 = OpBitcast %6 %64
       OpStore %39 %65
 %66 = OpLoad %6 %33
 %67 = OpBitcast %9 %66
       OpStore %40 %67
 %68 = OpLoad %9 %34
 %69 = OpBitcast %3 %68
       OpStore %41 %69
 %70 = OpLoad %9 %34
 %71 = OpBitcast %6 %70
       OpStore %42 %71
 %72 = OpLoad %9 %34
 %73 = OpBitcast %9 %72
       OpStore %43 %73
 %74 = OpLoad %3 %32
 %75 = OpLoad %3 %32
 %76 = OpCompositeConstruct %12 %74 %75
       OpStore %44 %76
 %77 = OpLoad %6 %33
 %78 = OpLoad %6 %33
 %79 = OpLoad %6 %33
 %80 = OpCompositeConstruct %14 %77 %78 %79
       OpStore %45 %80
 %81 = OpLoad %9 %34
 %82 = OpLoad %9 %34
 %83 = OpLoad %9 %34
 %84 = OpLoad %9 %34
 %85 = OpCompositeConstruct %16 %81 %82 %83 %84
       OpStore %46 %85
 %86 = OpLoad %12 %44
 %87 = OpBitcast %12 %86
       OpStore %47 %87
 %88 = OpLoad %12 %44
 %89 = OpBitcast %18 %88
       OpStore %48 %89
 %90 = OpLoad %12 %44
 %91 = OpBitcast %20 %90
       OpStore %49 %91
 %92 = OpLoad %14 %45
 %93 = OpBitcast %22 %92
       OpStore %50 %93
 %94 = OpLoad %14 %45
 %95 = OpBitcast %14 %94
       OpStore %51 %95
 %96 = OpLoad %14 %45
 %97 = OpBitcast %24 %96
       OpStore %52 %97
 %98 = OpLoad %16 %46
 %99 = OpBitcast %26 %98
       OpStore %53 %99
%100 = OpLoad %16 %46
%101 = OpBitcast %28 %100
       OpStore %54 %101
%102 = OpLoad %16 %46
%103 = OpBitcast %16 %102
       OpStore %55 %103
       OpReturn
       OpFunctionEnd)", {}, {}, true);
	}
}
