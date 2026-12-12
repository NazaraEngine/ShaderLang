// Copyright (C) 2026 Jérôme "SirLynix" Leclercq (lynix680@gmail.com)
// This file is part of the "Nazara Shading Language" project
// For conditions of distribution and use, see copyright notice in Config.hpp

#include <NZSL/GlslWriter.hpp>
#include <NazaraUtils/Algorithm.hpp>
#include <NazaraUtils/Bitset.hpp>
#include <NazaraUtils/CallOnExit.hpp>
#include <NazaraUtils/PathUtils.hpp>
#include <NZSL/Enums.hpp>
#include <NZSL/Ast/ConstantValue.hpp>
#include <NZSL/Ast/RecursiveVisitor.hpp>
#include <NZSL/Ast/Utils.hpp>
#include <NZSL/Lang/LangData.hpp>
#include <NZSL/Lang/Version.hpp>
#include <NZSL/Ast/Transformations/AliasTransformer.hpp>
#include <NZSL/Ast/Transformations/BindingResolverTransformer.hpp>
#include <NZSL/Ast/Transformations/CompoundAssignmentTransformer.hpp>
#include <NZSL/Ast/Transformations/ConstantPropagationTransformer.hpp>
#include <NZSL/Ast/Transformations/ConstantRemovalTransformer.hpp>
#include <NZSL/Ast/Transformations/EliminateUnusedTransformer.hpp>
#include <NZSL/Ast/Transformations/ForToWhileTransformer.hpp>
#include <NZSL/Ast/Transformations/IdentifierTransformer.hpp>
#include <NZSL/Ast/Transformations/IntrinsicTransformer.hpp>
#include <NZSL/Ast/Transformations/LiteralTransformer.hpp>
#include <NZSL/Ast/Transformations/LoopUnrollTransformer.hpp>
#include <NZSL/Ast/Transformations/ResolveTransformer.hpp>
#include <NZSL/Ast/Transformations/StructAssignmentTransformer.hpp>
#include <NZSL/Ast/Transformations/SwizzleTransformer.hpp>
#include <NZSL/Ast/Transformations/ValidationTransformer.hpp>
#include <fmt/format.h>
#include <frozen/unordered_map.h>
#include <frozen/unordered_set.h>
#include <tsl/ordered_set.h>
#include <cassert>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace nzsl
{
	namespace
	{
		constexpr std::string_view s_glslWriterFlipYUniformName = "_nzslFlipYValue";
		constexpr std::string_view s_glslWriterShaderDrawParametersBaseInstanceName = "_nzslBaseInstance";
		constexpr std::string_view s_glslWriterShaderDrawParametersBaseVertexName = "_nzslBaseVertex";
		constexpr std::string_view s_glslWriterShaderDrawParametersDrawIndexName = "_nzslDrawID";
		constexpr std::string_view s_glslWriterBlockBindingPrefix = "_nzslBinding";
		constexpr std::string_view s_glslWriterPushConstantPrefix = "_nzslPushConstant";
		constexpr std::string_view s_glslWriterVaryingPrefix = "_nzslVarying";
		constexpr std::string_view s_glslWriterInputPrefix = "_nzslIn";
		constexpr std::string_view s_glslWriterOutputPrefix = "_nzslOut";
		constexpr std::string_view s_glslWriterOutputVarName = "_nzslOutput";

		bool IsIntegerMix(Ast::IntrinsicExpression& node)
		{
			const Ast::ExpressionType& exprType = ResolveAlias(EnsureExpressionType(*node.parameters[1]));

			Ast::PrimitiveType type;
			if (IsVectorType(exprType))
				type = std::get<Ast::VectorType>(exprType).type;
			else if (IsPrimitiveType(exprType))
				type = std::get<Ast::PrimitiveType>(exprType);
			else
				return false;

			switch (type)
			{
				case Ast::PrimitiveType::Float32:
				case Ast::PrimitiveType::Float64:
				case Ast::PrimitiveType::String:
				case Ast::PrimitiveType::FloatLiteral:
				case Ast::PrimitiveType::IntLiteral:
					break;

				case Ast::PrimitiveType::Boolean:
				case Ast::PrimitiveType::Int32:
				case Ast::PrimitiveType::UInt32:
					return true;
			}

			return false;
		}

		enum class GlslCapability
		{
			None = -1,

			ConservativeDepth,                 // GLSL 4.2 or GL_ARB_conservative_depth or GL_EXT_conservative_depth (ES)
			EarlyFragmentTests,                // GLSL 4.2 or GLSL ES 3.1 or GL_ARB_shader_image_load_store 
			Float64,                           // GLSL 4.0 or GL_ARB_gpu_shader_fp64
			ImageSize,                         // GLSL 4.3 or GLSL ES 3.1 or GL_ARB_shader_image_size
			ShaderDrawParameters_BaseInstance, // GLSL 4.6 or GL_ARB_shader_draw_parameters
			ShaderDrawParameters_BaseVertex,   // GLSL 4.6 or GL_ARB_shader_draw_parameters
			ShaderDrawParameters_DrawIndex,    // GLSL 4.6 or GL_ARB_shader_draw_parameters
			ShaderIntegerMix,                  // GLSL 4.5 or GLSL ES 3.1 or GL_EXT_shader_integer_mix
			SSBO,                              // GLSL 4.3 or GLSL ES 3.1 or GL_ARB_shader_storage_buffer_object
			Texture1D                          // GLSL non-ES
		};

		struct GlslBuiltin
		{
			std::string_view identifier;
			GlslCapability requiredCapability;
		};

		constexpr auto s_glslBuiltinMapping = frozen::make_unordered_map<Ast::BuiltinEntry, GlslBuiltin>({
			{ Ast::BuiltinEntry::BaseInstance,            { "gl_BaseInstance",         GlslCapability::ShaderDrawParameters_BaseInstance } },
			{ Ast::BuiltinEntry::BaseVertex,              { "gl_BaseVertex",           GlslCapability::ShaderDrawParameters_BaseVertex } },
			{ Ast::BuiltinEntry::DrawIndex,               { "gl_DrawID",               GlslCapability::ShaderDrawParameters_DrawIndex } },
			{ Ast::BuiltinEntry::FragCoord,               { "gl_FragCoord",            GlslCapability::None } },
			{ Ast::BuiltinEntry::FragDepth,               { "gl_FragDepth",            GlslCapability::None } },
			{ Ast::BuiltinEntry::FrontFacing,             { "gl_FrontFacing",          GlslCapability::None } },
			{ Ast::BuiltinEntry::GlocalInvocationIndices, { "gl_GlobalInvocationID",   GlslCapability::None } },
			{ Ast::BuiltinEntry::InstanceIndex,           { "gl_InstanceID",           GlslCapability::ShaderDrawParameters_BaseInstance } },
			{ Ast::BuiltinEntry::LocalInvocationIndex,    { "gl_LocalInvocationIndex", GlslCapability::None } },
			{ Ast::BuiltinEntry::LocalInvocationIndices,  { "gl_LocalInvocationID",    GlslCapability::None } },
			{ Ast::BuiltinEntry::VertexIndex,             { "gl_VertexID",             GlslCapability::None } },
			{ Ast::BuiltinEntry::VertexPosition,          { "gl_Position",             GlslCapability::None } },
			{ Ast::BuiltinEntry::WorkgroupCount,          { "gl_NumWorkGroups",        GlslCapability::None } },
			{ Ast::BuiltinEntry::WorkgroupIndices,        { "gl_WorkGroupID",          GlslCapability::None } }
		});

		struct GlslWriterPreVisitor : Ast::RecursiveVisitor
		{
			void RegisterPrecisionQualifiers(const Ast::ExpressionType& type)
			{
				if (IsSamplerType(type))
					requiredPrecisionQualifiers.insert(type);
				else if (IsTextureType(type))
				{
					// access qualifiers and format are not part of the type in GLSL, so uniformise them to prevent multiple declarations
					Ast::TextureType textureType = std::get<Ast::TextureType>(type);
					textureType.accessPolicy = AccessPolicy::ReadWrite;
					textureType.format = ImageFormat::Unknown;
					requiredPrecisionQualifiers.insert(textureType);
				}
				else if (IsArrayType(type))
					RegisterPrecisionQualifiers(std::get<Ast::ArrayType>(type).InnerType());
				else if (IsDynArrayType(type))
					RegisterPrecisionQualifiers(std::get<Ast::DynArrayType>(type).InnerType());
			}

			void RegisterStructType(const Ast::ExpressionType& type)
			{
				if (IsStorageType(type))
				{
					// access qualifiers and format are not part of the type in GLSL, so uniformise them to prevent multiple declarations
					Ast::StorageType storageType = std::get<Ast::StorageType>(type);
					storageType.accessPolicy = AccessPolicy::ReadWrite;
					requiredPrecisionQualifiers.insert(storageType);

					usedStructs.UnboundedSet(storageType.containedType.structIndex);
				}
				else if (IsUniformType(type))
					usedStructs.UnboundedSet(std::get<Ast::UniformType>(type).containedType.structIndex);
				else if (IsStructType(type))
					usedStructs.UnboundedSet(std::get<Ast::StructType>(type).structIndex);
				else if (IsArrayType(type))
					RegisterStructType(std::get<Ast::ArrayType>(type).InnerType());
				else if (IsDynArrayType(type))
					RegisterStructType(std::get<Ast::DynArrayType>(type).InnerType());
			}

			void Resolve()
			{
				usedStructs.Resize(bufferStructs.GetSize());
				usedStructs.PerformsNOT(usedStructs); //< ~
				bufferStructs &= usedStructs;
			}

			using RecursiveVisitor::Visit;

			void Visit(Ast::CallFunctionExpression& node) override
			{
				RecursiveVisitor::Visit(node);

				assert(currentFunction);
				currentFunction->calledFunctions.UnboundedSet(std::get<Ast::FunctionType>(*GetExpressionType(*node.targetFunction)).funcIndex);
			}

			void Visit(Ast::ConditionalExpression& /*node*/) override
			{
				throw std::runtime_error("unexpected conditional expression, is shader sanitized?");
			}

			void Visit(Ast::ConditionalStatement& /*node*/) override
			{
				throw std::runtime_error("unexpected conditional statement, is shader sanitized?");
			}

			void Visit(Ast::DeclareExternalStatement& node) override
			{
				auto testStructLayout = [&](std::size_t structIndex, auto&& callback) -> bool
				{
					const Ast::StructDescription* structDesc = Nz::Retrieve(structs, structIndex);
					if (!structDesc->layout.HasValue())
						return false;

					return callback(structDesc->layout.GetResultingValue());
				};

				for (const auto& extVar : node.externalVars)
				{
					const Ast::ExpressionType& type = extVar.type.GetResultingValue();
					if (IsStorageType(type))
					{
						std::size_t structIndex = std::get<Ast::StorageType>(type).containedType.structIndex;
						if (testStructLayout(structIndex, [](Ast::MemoryLayout layout) { return layout == Ast::MemoryLayout::Scalar; }))
							requiredExtensions.emplace("GL_EXT_scalar_block_layout");

						capabilities.insert(GlslCapability::SSBO);
						bufferStructs.UnboundedSet(structIndex);
					}
					else if (IsUniformType(type))
					{
						std::size_t structIndex = std::get<Ast::UniformType>(type).containedType.structIndex;
						if (testStructLayout(structIndex, [](Ast::MemoryLayout layout) { return layout == Ast::MemoryLayout::Scalar || layout == Ast::MemoryLayout::Std430; }))
							requiredExtensions.emplace("GL_EXT_scalar_block_layout");

						bufferStructs.UnboundedSet(structIndex);
					}
					else
						RegisterPrecisionQualifiers(type);
				}

				RecursiveVisitor::Visit(node);
			}

			void Visit(Ast::DeclareFunctionStatement& node) override
			{
				// Dismiss function if it's an entry point of another type than the one selected
				if (node.entryStage.HasValue())
				{
					ShaderStageType stage = node.entryStage.GetResultingValue();

					if (selectedStage)
					{
						if (stage != *selectedStage)
							return;

						assert(!entryPoint);
						entryPoint = &node;
					}
					else
					{
						if (entryPoint)
							throw std::runtime_error("multiple entry point functions found, this is not allowed in GLSL, please select one");

						entryPoint = &node;
					}

					if (stage == ShaderStageType::Fragment)
					{
						if (node.depthWrite.HasValue())
							capabilities.insert(GlslCapability::ConservativeDepth);

						if (node.earlyFragmentTests.HasValue())
						{
							if (node.earlyFragmentTests.GetResultingValue())
								capabilities.insert(GlslCapability::EarlyFragmentTests);
						}
					}

					if (!node.parameters.empty())
					{
						assert(node.parameters.size() == 1);
						auto& parameter = node.parameters.front();
						const auto& parameterType = parameter.type.GetResultingValue();

						assert(std::holds_alternative<Ast::StructType>(parameterType));

						std::size_t structIndex = std::get<Ast::StructType>(parameterType).structIndex;
						const Ast::StructDescription* structDesc = Nz::Retrieve(structs, structIndex);

						for (const auto& member : structDesc->members)
						{
							if (member.cond.HasValue() && !member.cond.GetResultingValue())
								continue;

							if (member.builtin.HasValue())
							{
								auto it = s_glslBuiltinMapping.find(member.builtin.GetResultingValue());
								assert(it != s_glslBuiltinMapping.end());

								const GlslBuiltin& builtin = it->second;
								capabilities.insert(builtin.requiredCapability);
							}
						}
					}
				}

				assert(node.funcIndex);
				assert(functions.find(node.funcIndex.value()) == functions.end());
				FunctionData& funcData = functions[node.funcIndex.value()];
				funcData.name = node.name + moduleSuffix;
				funcData.node = &node;

				currentFunction = &funcData;

				RecursiveVisitor::Visit(node);

				currentFunction = nullptr;
			}

			void Visit(Ast::DeclareStructStatement& node) override
			{
				structs[node.structIndex.value()] = &node.description;

				for (const auto& member : node.description.members)
					RegisterStructType(member.type.GetResultingValue());

				RecursiveVisitor::Visit(node);
			}

			void Visit(Ast::DeclareVariableStatement& node) override
			{
				RegisterStructType(node.varType.GetResultingValue());

				RecursiveVisitor::Visit(node);
			}

			void Visit(Ast::IntrinsicExpression& node) override
			{
				RecursiveVisitor::Visit(node);

				// Detect select used on integer/booleans mix as they're a separate feature in GLSL
				if (node.intrinsic == Ast::IntrinsicType::Select && IsIntegerMix(node))
					capabilities.insert(GlslCapability::ShaderIntegerMix);

				if (node.intrinsic == Ast::IntrinsicType::TextureQuerySize)
					capabilities.insert(GlslCapability::ImageSize);
			}

			struct FunctionData
			{
				std::string name;
				Nz::Bitset<> calledFunctions;
				Ast::DeclareFunctionStatement* node;
			};

			FunctionData* currentFunction = nullptr;

			std::optional<ShaderStageType> selectedStage;
			std::string moduleSuffix;
			std::unordered_map<std::size_t, FunctionData> functions;
			std::unordered_map<std::size_t, Ast::StructDescription*> structs;
			tsl::ordered_set<GlslCapability> capabilities;
			tsl::ordered_set<Ast::ExpressionType> requiredPrecisionQualifiers;
			tsl::ordered_set<std::string_view> requiredExtensions;
			Nz::Bitset<> bufferStructs; //< structs used only in UBO/SSBO that shouldn't be declared as such in GLSL
			Nz::Bitset<> usedStructs; //< & with bufferStructs, to handle case where a UBO/SSBO struct is declared as a variable (which is allowed) or member of a struct
			Ast::DeclareFunctionStatement* entryPoint = nullptr;
		};
	}


	struct GlslWriter::State
	{
		State(const BackendParameters& backendParameters, const GlslWriter::Parameters& glslParameters) :
		backendParameters(backendParameters),
		glslParameters(glslParameters)
		{
		}

		struct InOutField
		{
			std::string memberName;
			std::variant<Ast::BuiltinEntry, std::string> targetName;
		};

		struct StructData
		{
			std::string nameOverride;
			const Ast::StructDescription* desc;
		};

		std::string moduleSuffix;
		std::stringstream stream;
		std::vector<InOutField> inputFields;
		std::vector<InOutField> outputFields;
		std::unordered_map<std::size_t, std::string> constantNames;
		std::unordered_map<std::size_t, StructData> structs;
		std::unordered_map<std::size_t, std::string> variableNames;
		std::unordered_map<std::string, unsigned int> explicitStorageBlockBinding;
		std::unordered_map<std::string, unsigned int> explicitTextureBinding;
		std::unordered_map<std::string, unsigned int> explicitUniformBlockBinding;
		std::unordered_set<std::string> reservedNames;
		Nz::Bitset<> declaredFunctions;
		const BackendParameters& backendParameters;
		const GlslWriter::Parameters& glslParameters;
		GlslWriterPreVisitor previsitor;
		ShaderStageType stage;
		bool requiresExplicitUniformBinding = false;
		bool supportsVaryingLocations = true;
		bool isInEntryPoint = false;
		bool hasDrawParametersBaseInstanceUniform = false;
		bool hasDrawParametersBaseVertexUniform = false;
		bool hasDrawParametersDrawIndexUniform = false;
		bool hasIntegerMix = false;
		int streamEmptyLine = 1;
		unsigned int indentLevel = 0;
	};

	auto GlslWriter::Generate(std::optional<ShaderStageType> shaderStage, Ast::Module& module, const BackendParameters& parameters, const Parameters& glslParameters) -> GlslWriter::Output
	{
		State state(parameters, glslParameters);

		m_currentState = &state;
		NAZARA_DEFER({ m_currentState = nullptr; });

		if (parameters.backendPasses)
		{
			Ast::TransformerExecutor executor;
			if (parameters.backendPasses.Test(BackendPass::Resolve))
			{
				executor.AddPass<Ast::ResolveTransformer>([&](Ast::ResolveTransformer::Options& opt)
				{
					opt.moduleResolver = parameters.shaderModuleResolver;
				});
			}

			if (parameters.backendPasses.Test(BackendPass::TargetRequired))
				RegisterPasses(executor);

			if (parameters.backendPasses.Test(BackendPass::Optimize))
				executor.AddPass<Ast::ConstantPropagationTransformer>();

			if (parameters.backendPasses.Test(BackendPass::Validate))
			{
				executor.AddPass<Ast::ValidationTransformer>([](Ast::ValidationTransformer::Options& opt)
				{
					opt.allowUntyped = false;
					opt.checkIndices = true;
				});
			}

			Ast::TransformerContext context;
			context.optionValues = parameters.optionValues;

			executor.Transform(module, context);
		}

		if (parameters.backendPasses.Test(BackendPass::RemoveDeadCode))
		{
			Ast::DependencyCheckerVisitor::Config dependencyConfig;
			dependencyConfig.usedShaderStages = (shaderStage) ? *shaderStage : ShaderStageType_All; //< only one should exist anyway

			Ast::EliminateUnusedPass(module, dependencyConfig);
		}

		// Previsitor
		for (Ast::ModuleFeature feature : module.metadata->enabledFeatures)
		{
			switch (feature)
			{
				case Ast::ModuleFeature::Float64:
					state.previsitor.capabilities.insert(GlslCapability::Float64);
					break;

				case Ast::ModuleFeature::PrimitiveExternals:
					// supported by GLSL core
					break;

				case Ast::ModuleFeature::Texture1D:
					state.previsitor.capabilities.insert(GlslCapability::Texture1D);
					break;
			}
		}

		state.previsitor.selectedStage = shaderStage;

		for (const auto& importedModule : module.importedModules)
		{
			state.previsitor.moduleSuffix = importedModule.identifier;
			importedModule.module->rootNode->Visit(state.previsitor);
		}

		state.previsitor.moduleSuffix = {};
		module.rootNode->Visit(state.previsitor);

		state.previsitor.Resolve();

		if (!state.previsitor.entryPoint)
			throw std::runtime_error("no entry point found");

		assert(state.previsitor.entryPoint->entryStage.HasValue());
		m_currentState->stage = state.previsitor.entryPoint->entryStage.GetResultingValue();

		// Code generation
		AppendHeader();

		for (const auto& importedModule : module.importedModules)
		{
			if (m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
			{
				AppendComment("Module " + importedModule.module->metadata->moduleName);
				AppendModuleComments(*importedModule.module);
				AppendLine();
			}

			m_currentState->moduleSuffix = importedModule.identifier;
			importedModule.module->rootNode->Visit(*this);

			AppendLine();
		}

		if (m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
		{
			if (!module.importedModules.empty())
				AppendComment("Main module");

			AppendModuleComments(module);
			AppendLine();
		}

		m_currentState->moduleSuffix = {};
		module.rootNode->Visit(*this);

		Output output;
		output.code = std::move(state.stream).str();
		output.explicitStorageBlockBinding = std::move(state.explicitStorageBlockBinding);
		output.explicitTextureBinding = std::move(state.explicitTextureBinding);
		output.explicitUniformBlockBinding = std::move(state.explicitUniformBlockBinding);
		output.usesDrawParameterBaseInstanceUniform = m_currentState->hasDrawParametersBaseInstanceUniform;
		output.usesDrawParameterBaseVertexUniform = m_currentState->hasDrawParametersBaseVertexUniform;
		output.usesDrawParameterDrawIndexUniform = m_currentState->hasDrawParametersDrawIndexUniform;

		return output;
	}

	void GlslWriter::SetEnv(Environment environment)
	{
		m_environment = std::move(environment);
	}

	std::string_view GlslWriter::GetDrawParameterBaseInstanceUniformName()
	{
		return s_glslWriterShaderDrawParametersBaseInstanceName;
	}

	std::string_view GlslWriter::GetDrawParameterBaseVertexUniformName()
	{
		return s_glslWriterShaderDrawParametersBaseVertexName;
	}

	std::string_view GlslWriter::GetDrawParameterDrawIndexUniformName()
	{
		return s_glslWriterShaderDrawParametersDrawIndexName;
	}

	std::string_view GlslWriter::GetFlipYUniformName()
	{
		return s_glslWriterFlipYUniformName;
	}

	void GlslWriter::RegisterPasses(Ast::TransformerExecutor& executor)
	{
		static constexpr auto s_reservedKeywords = frozen::make_unordered_set<frozen::string>({
			// All reserved GLSL keywords as of GLSL ES 3.2
			"active", "asm", "atomic_uint", "attribute", "bool", "break", "buffer", "bvec2", "bvec3", "bvec4", "case", "cast", "centroid", "class", "coherent", "common", "const", "continue", "default", "discard", "dmat2", "dmat2x2", "dmat2x3", "dmat2x4", "dmat3", "dmat3x2", "dmat3x3", "dmat3x4", "dmat4", "dmat4x2", "dmat4x3", "dmat4x4", "do", "double", "dvec2", "dvec3", "dvec4", "else", "enum", "extern", "external", "false", "filter", "fixed", "flat", "float", "for", "fvec2", "fvec3", "fvec4", "goto", "half", "highp", "hvec2", "hvec3", "hvec4", "if", "iimage1D", "iimage1DArray", "iimage2D", "iimage2DArray", "iimage2DMS", "iimage2DMSArray", "iimage2DRect", "iimage3D", "iimageBuffer", "iimageCube", "iimageCubeArray", "image1D", "image1DArray", "image2D", "image2DArray", "image2DMS", "image2DMSArray", "image2DRect", "image3D", "imageBuffer", "imageCube", "imageCubeArray", "in", "inline", "inout", "input", "int", "interface", "invariant", "isampler1D", "isampler1DArray", "isampler2D", "isampler2DArray", "isampler2DMS", "isampler2DMSArray", "isampler2DRect", "isampler3D", "isamplerBuffer", "isamplerCube", "isamplerCubeArray", "isubpassInput", "isubpassInputMS", "itexture2D", "itexture2DArray", "itexture2DMS", "itexture2DMSArray", "itexture3D", "itextureBuffer", "itextureCube", "itextureCubeArray", "ivec2", "ivec3", "ivec4", "layout", "long", "lowp", "mat2", "mat2x2", "mat2x3", "mat2x4", "mat3", "mat3x2", "mat3x3", "mat3x4", "mat4", "mat4x2", "mat4x3", "mat4x4", "mediump", "namespace", "noinline", "noperspective", "out", "output", "partition", "patch", "precise", "precision", "public", "readonly", "resource", "restrict", "return", "sample", "sampler", "sampler1D", "sampler1DArray", "sampler1DArrayShadow", "sampler1DShadow", "sampler2D", "sampler2DArray", "sampler2DArrayShadow", "sampler2DMS", "sampler2DMSArray", "sampler2DRect", "sampler2DRectShadow", "sampler2DShadow", "sampler3D", "sampler3DRect", "samplerBuffer", "samplerCube", "samplerCubeArray", "samplerCubeArrayShadow", "samplerCubeShadow", "samplerShadow", "shared", "short", "sizeof", "smooth", "static", "struct", "subpassInput", "subpassInputMS", "subroutine", "superp", "switch", "template", "texture2D", "texture2DArray", "texture2DMS", "texture2DMSArray", "texture3D", "textureBuffer", "textureCube", "textureCubeArray", "this", "true", "typedef", "uimage1D", "uimage1DArray", "uimage2D", "uimage2DArray", "uimage2DMS", "uimage2DMSArray", "uimage2DRect", "uimage3D", "uimageBuffer", "uimageCube", "uimageCubeArray", "uint", "uniform", "union", "unsigned", "usampler1D", "usampler1DArray", "usampler2D", "usampler2DArray", "usampler2DMS", "usampler2DMSArray", "usampler2DRect", "usampler3D", "usamplerBuffer", "usamplerCube", "usamplerCubeArray", "using", "usubpassInput", "usubpassInputMS", "utexture2D", "utexture2DArray", "utexture2DMS", "utexture2DMSArray", "utexture3D", "utextureBuffer", "utextureCube", "utextureCubeArray", "uvec2", "uvec3", "uvec4", "varying", "vec2", "vec3", "vec4", "void", "volatile", "while", "writeonly",
			// GLSL intrinsic functions (WIP)
			"abs", "acos", "acosh", "asin", "asinh", "atan", "atanh", "ceil", "clamp", "cos", "cosh", "cross", "degrees", "distance", "dot", "exp", "exp2", "floor", "fract", "imageLoad", "imageSize", "imageStore", "inverse", "inversesqrt", "length", "log", "log2", "max", "min", "mix", "normalize", "pow", "radians", "reflect", "round", "roundEven", "sign", "sin", "sinh", "sqrt", "tan", "tanh", "texelFetch", "texture", "textureLod", "textureSize", "transpose", "trunc",
		});

		// We need two identifiers passes, the first one to rename reserved/forbidden variable names and the second one to ensure all variables name are uniques (which isn't guaranteed by the transformation passes)
		// We can't do this at once at the end because transformations passes will introduce variables prefixed by _nzsl which is forbidden in user code
		Ast::IdentifierTransformer::Options firstIdentifierPassOptions;
		firstIdentifierPassOptions.makeVariableNameUnique = false;
		firstIdentifierPassOptions.identifierSanitizer = [](std::string& identifier, Ast::IdentifierCategory /*category*/)
		{
			using namespace std::string_view_literals;

			// Identifier can't start with _nzsl
			if (identifier.compare(0, 5, "_nzsl") == 0)
			{
				identifier.replace(0, 5, "_"sv);
				return true;
			}

			return false;
		};

		Ast::IdentifierTransformer::Options secondIdentifierPassOptions;
		secondIdentifierPassOptions.makeVariableNameUnique = true;
		secondIdentifierPassOptions.identifierSanitizer = [](std::string& identifier, Ast::IdentifierCategory /*category*/)
		{
			using namespace std::string_view_literals;

			bool nameChanged = false;
			while (s_reservedKeywords.count(frozen::string(identifier)) != 0)
			{
				identifier += '_';
				nameChanged = true;
			}

			// Identifier can't start with gl_
			if (identifier.compare(0, 3, "gl_") == 0)
			{
				identifier.replace(0, 3, "_gl_"sv);
				nameChanged = true;
			}

			// Replace __ by _X_
			std::size_t startPos = 0;
			while ((startPos = identifier.find("__"sv, startPos)) != std::string::npos)
			{
				std::size_t endPos = identifier.find_first_not_of('_', startPos);
				identifier.replace(startPos, endPos - startPos, fmt::format("{}{}_", (startPos == 0) ? "_" : "", endPos - startPos));

				startPos = endPos;
				nameChanged = true;
			}

			return nameChanged;
		};

		executor.AddPass<Ast::LoopUnrollTransformer>();
		executor.AddPass<Ast::LiteralTransformer>();
		executor.AddPass<Ast::IdentifierTransformer>(firstIdentifierPassOptions);
		executor.AddPass<Ast::ForToWhileTransformer>();
		executor.AddPass<Ast::StructAssignmentTransformer>([](Ast::StructAssignmentTransformer::Options& opt)
		{
			opt.splitWrappedArrayAssignation = false;
			opt.splitWrappedStructAssignation = true; //< TODO: Only split for base uniforms/storage
		});
		executor.AddPass<Ast::SwizzleTransformer>([](Ast::SwizzleTransformer::Options& opt)
		{
			opt.removeScalarSwizzling = true;
		});
		executor.AddPass<Ast::CompoundAssignmentTransformer>([](Ast::CompoundAssignmentTransformer::Options& opt)
		{
			opt.removeCompoundAssignmentMask = Ast::AssignType::CompoundLogicalAnd | Ast::AssignType::CompoundLogicalOr;
		});
		executor.AddPass<Ast::BindingResolverTransformer>();
		executor.AddPass<Ast::ConstantRemovalTransformer>([](Ast::ConstantRemovalTransformer::Options& opt)
		{
			opt.removeConstArraySize = false;
			opt.removeTypeConstant = false;
		});
		executor.AddPass<Ast::IntrinsicTransformer>([](Ast::IntrinsicTransformer::Options& opt)
		{
			opt.transformClamp01 = true;
		});
		executor.AddPass<Ast::AliasTransformer>();
		executor.AddPass<Ast::IdentifierTransformer>(secondIdentifierPassOptions);
	}

	void GlslWriter::Append(const Ast::AliasType& /*aliasType*/)
	{
		throw std::runtime_error("unexpected AliasType");
	}

	void GlslWriter::Append(const Ast::ArrayType& type)
	{
		AppendArray(type);
	}

	void GlslWriter::Append(Ast::BuiltinEntry builtin)
	{
		unsigned int glVersion = m_environment.glMajorVersion * 100 + m_environment.glMinorVersion * 10;

		switch (builtin)
		{
			case Ast::BuiltinEntry::BaseInstance:
			{
				if (m_currentState->hasDrawParametersBaseInstanceUniform)
					Append(s_glslWriterShaderDrawParametersBaseInstanceName);
				else if (!m_environment.glES && glVersion >= 460)
					Append("gl_BaseInstance");
				else
					Append("gl_BaseInstanceARB");
				break;
			}

			case Ast::BuiltinEntry::BaseVertex:
			{
				if (m_currentState->hasDrawParametersBaseVertexUniform)
					Append(s_glslWriterShaderDrawParametersBaseVertexName);
				else if (!m_environment.glES && glVersion >= 460)
					Append("gl_BaseVertex");
				else
					Append("gl_BaseVertexARB");
				break;
			}

			case Ast::BuiltinEntry::DrawIndex:
			{
				if (m_currentState->hasDrawParametersDrawIndexUniform)
					Append(s_glslWriterShaderDrawParametersDrawIndexName);
				else if (!m_environment.glES && glVersion >= 460)
					Append("gl_DrawID");
				else
					Append("gl_DrawIDARB");
				break;
			}

			case Ast::BuiltinEntry::InstanceIndex:
			{
				Append("(", Ast::BuiltinEntry::BaseInstance, " + gl_InstanceID)");
				break;
			}

			default:
			{
				auto it = s_glslBuiltinMapping.find(builtin);
				assert(it != s_glslBuiltinMapping.end());
				Append(it->second.identifier);
			}
		}
	}

	void GlslWriter::Append(const Ast::DynArrayType& type)
	{
		AppendArray(type);
	}

	void GlslWriter::Append(const Ast::ExpressionType& type)
	{
		std::visit([&](auto&& arg)
		{
			Append(arg);
		}, type);
	}

	void GlslWriter::Append(const Ast::ExpressionValue<Ast::ExpressionType>& type)
	{
		Append(type.GetResultingValue());
	}

	void GlslWriter::Append(const Ast::FunctionType& /*functionType*/)
	{
		throw std::runtime_error("unexpected FunctionType");
	}

	void GlslWriter::Append(const Ast::ImplicitArrayType& /*type*/)
	{
		throw std::runtime_error("unexpected ImplicitArrayType");
	}

	void GlslWriter::Append(const Ast::ImplicitMatrixType& /*type*/)
	{
		throw std::runtime_error("unexpected ImplicitMatrixType");
	}

	void GlslWriter::Append(const Ast::ImplicitVectorType& /*type*/)
	{
		throw std::runtime_error("unexpected ImplicitVectorType");
	}

	void GlslWriter::Append(Ast::InterpolationQualifier interpolation)
	{
		switch (interpolation)
		{
			case Ast::InterpolationQualifier::Flat:          return Append("flat");
			case Ast::InterpolationQualifier::NoPerspective: return Append("noperspective");
			case Ast::InterpolationQualifier::Smooth:        return Append("smooth");
		}
	}

	void GlslWriter::Append(const Ast::IntrinsicFunctionType& /*intrinsicFunctionType*/)
	{
		throw std::runtime_error("unexpected intrinsic function type");
	}

	void GlslWriter::Append(const Ast::MatrixType& matrixType)
	{
		if (matrixType.type == Ast::PrimitiveType::Float64)
			Append("d");

		if (matrixType.columnCount == matrixType.rowCount)
		{
			Append("mat");
			Append(matrixType.columnCount);
		}
		else
		{
			Append("mat");
			Append(matrixType.columnCount);
			Append("x");
			Append(matrixType.rowCount);
		}
	}

	void GlslWriter::Append(const Ast::MethodType& /*methodType*/)
	{
		throw std::runtime_error("unexpected method type");
	}

	void GlslWriter::Append(const Ast::ModuleType& /*moduleType*/)
	{
		throw std::runtime_error("unexpected module type");
	}

	void GlslWriter::Append(Ast::MemoryLayout layout)
	{
		switch (layout)
		{
			case Ast::MemoryLayout::Std140: Append("std140"); break;
			case Ast::MemoryLayout::Std430: Append("std430"); break;
			case Ast::MemoryLayout::Scalar: Append("scalar"); break;
		}
	}

	void GlslWriter::Append(const Ast::NamedExternalBlockType& /*namedExternalBlockType*/)
	{
		throw std::runtime_error("unexpected named external block type");
	}

	void GlslWriter::Append(Ast::NoType)
	{
		return Append("void");
	}

	void GlslWriter::Append(Ast::PrimitiveType type)
	{
		switch (type)
		{
			case Ast::PrimitiveType::Boolean: return Append("bool");
			case Ast::PrimitiveType::Float32: return Append("float");
			case Ast::PrimitiveType::Float64: return Append("double");
			case Ast::PrimitiveType::Int32:   return Append("int");
			case Ast::PrimitiveType::UInt32:  return Append("uint");

			case Ast::PrimitiveType::FloatLiteral: throw std::runtime_error("unexpected untyped float");
			case Ast::PrimitiveType::IntLiteral:   throw std::runtime_error("unexpected untyped integer");
			case Ast::PrimitiveType::String:       throw std::runtime_error("unexpected string type");
		}
	}

	void GlslWriter::Append(const Ast::PushConstantType& pushConstantType)
	{
		Append(pushConstantType.containedType);
	}

	void GlslWriter::Append(const Ast::SamplerType& samplerType)
	{
		switch (samplerType.sampledType)
		{
			case Ast::PrimitiveType::Boolean:
				throw std::runtime_error("unexpected bool type for sampler");
			case Ast::PrimitiveType::Float64:
				throw std::runtime_error("unexpected f64 type for sampler");

			case Ast::PrimitiveType::Float32:
				break;

			case Ast::PrimitiveType::Int32:   Append("i"); break;
			case Ast::PrimitiveType::UInt32:  Append("u"); break;

			case Ast::PrimitiveType::String:
				throw std::runtime_error("unexpected string type for sampler");

			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				throw std::runtime_error("unexpected untyped for sampler");
		}

		Append("sampler");

		switch (samplerType.dim)
		{
			case ImageType::E1D:       Append("1D");      break;
			case ImageType::E1D_Array: Append("1DArray"); break;
			case ImageType::E2D:       Append("2D");      break;
			case ImageType::E2D_Array: Append("2DArray"); break;
			case ImageType::E3D:       Append("3D");      break;
			case ImageType::Cubemap:   Append("Cube");    break;
		}

		if (samplerType.depth)
			Append("Shadow");
	}

	void GlslWriter::Append(const Ast::StorageType& /*storageType*/)
	{
		throw std::runtime_error("unexpected StorageType");
	}

	void GlslWriter::Append(const Ast::StructType& structType)
	{
		const auto& structData = Nz::Retrieve(m_currentState->structs, structType.structIndex);
		Append(structData.nameOverride);
	}

	void GlslWriter::Append(const Ast::TextureType& textureType)
	{
		switch (textureType.baseType)
		{
			case Ast::PrimitiveType::Boolean:
				throw std::runtime_error("unexpected bool type for texture");
			case Ast::PrimitiveType::Float64:
				throw std::runtime_error("unexpected f64 type for texture");

			case Ast::PrimitiveType::Float32:
				break;

			case Ast::PrimitiveType::Int32:   Append("i"); break;
			case Ast::PrimitiveType::UInt32:  Append("u"); break;

			case Ast::PrimitiveType::String:
				throw std::runtime_error("unexpected string type for texture");

			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				throw std::runtime_error("unexpected untyped for texture");
		}

		Append("image");

		switch (textureType.dim)
		{
			case ImageType::E1D:       Append("1D");      break;
			case ImageType::E1D_Array: Append("1DArray"); break;
			case ImageType::E2D:       Append("2D");      break;
			case ImageType::E2D_Array: Append("2DArray"); break;
			case ImageType::E3D:       Append("3D");      break;
			case ImageType::Cubemap:   Append("Cube");    break;
		}
	}

	void GlslWriter::Append(const Ast::Type& /*type*/)
	{
		throw std::runtime_error("unexpected Type");
	}

	void GlslWriter::Append(const Ast::UniformType& /*uniformType*/)
	{
		throw std::runtime_error("unexpected UniformType");
	}

	void GlslWriter::Append(const Ast::VectorType& vecType)
	{
		switch (vecType.type)
		{
			case Ast::PrimitiveType::Boolean: Append("b"); break;
			case Ast::PrimitiveType::Float32: break;
			case Ast::PrimitiveType::Float64: Append("d"); break;
			case Ast::PrimitiveType::Int32:   Append("i"); break;
			case Ast::PrimitiveType::UInt32:  Append("u"); break;

			case Ast::PrimitiveType::FloatLiteral: throw std::runtime_error("unexpected FloatLiteral type");
			case Ast::PrimitiveType::IntLiteral:   throw std::runtime_error("unexpected IntLiteral type");
			case Ast::PrimitiveType::String:       throw std::runtime_error("unexpected string type");
		}

		Append("vec");
		Append(vecType.componentCount);
	}

	template<typename T>
	void GlslWriter::Append(const T& param)
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		if (m_currentState->streamEmptyLine > 0)
		{
			for (std::size_t i = 0; i < m_currentState->indentLevel; ++i)
				m_currentState->stream << '\t';

			m_currentState->streamEmptyLine = 0;
		}

		m_currentState->stream << param;
	}

	template<typename T1, typename T2, typename... Args>
	void GlslWriter::Append(const T1& firstParam, const T2& secondParam, Args&&... params)
	{
		Append(firstParam);
		Append(secondParam, std::forward<Args>(params)...);
	}

	template<typename... Args>
	void GlslWriter::Append(const std::variant<Args...>& param)
	{
		std::visit([&](auto&& arg)
		{
			Append(arg);
		}, param);
	}

	void GlslWriter::AppendArray(const Ast::ExpressionType& type, const std::string& varName)
	{
		std::vector<std::uint32_t> lengths;

		const Ast::ExpressionType* exprType = &type;
		for (;;)
		{
			if (Ast::IsArrayType(*exprType))
			{
				const auto& arrayType = std::get<Ast::ArrayType>(*exprType);
				lengths.push_back(arrayType.length);

				exprType = &arrayType.InnerType();
			}
			else if (Ast::IsDynArrayType(*exprType))
			{
				const auto& arrayType = std::get<Ast::DynArrayType>(*exprType);
				lengths.push_back(0);

				exprType = &arrayType.InnerType();
			}
			else
				break;
		}

		assert(!Ast::IsArrayType(*exprType) && !Ast::IsDynArrayType(*exprType));
		Append(*exprType);

		if (!varName.empty())
			Append(" ", varName);

		for (std::uint32_t lengthAttribute : lengths)
		{
			Append("[");
			if (lengthAttribute > 0)
				Append(lengthAttribute);
			Append("]");
		}
	}

	void GlslWriter::AppendComment(std::string_view section)
	{
		std::size_t lineFeed = section.find('\n');
		if (lineFeed != section.npos)
		{
			std::size_t previousCut = 0;

			AppendLine("/*");
			do
			{
				AppendLine(section.substr(previousCut, lineFeed - previousCut));
				previousCut = lineFeed + 1;
			} while ((lineFeed = section.find('\n', previousCut)) != section.npos);
			AppendLine(section.substr(previousCut));
			AppendLine("*/");
		}
		else
			AppendLine("// ", section);
	}

	void GlslWriter::AppendCommentSection(std::string_view section)
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		std::string stars((section.size() < 33) ? (36 - section.size()) / 2 : 3, '*');
		Append("/*", stars, ' ', section, ' ', stars, "*/");
		AppendLine();
	}

	void GlslWriter::AppendFunctionDeclaration(const Ast::DeclareFunctionStatement& node, const std::string& nameOverride, bool forward)
	{
		Append(node.returnType, " ", nameOverride, "(");

		bool first = true;
		for (const auto& parameter : node.parameters)
		{
			if (!first)
				Append(", ");

			first = false;

			if (parameter.semantic == Ast::FunctionParameterSemantic::InOut)
			{
				Append("inout ");
			}
			else if (parameter.semantic == Ast::FunctionParameterSemantic::Out)
			{
				Append("out ");
			}

			AppendVariableDeclaration(parameter.type.GetResultingValue(), parameter.name);
		}
		AppendLine((forward) ? ");" : ")");
	}

	void GlslWriter::AppendHeader()
	{
		unsigned int glslVersion;
		unsigned int glVersion = m_environment.glMajorVersion * 100 + m_environment.glMinorVersion * 10;
		if (m_environment.glES)
		{
			if (glVersion >= 300)
				glslVersion = glVersion;
			else if (m_environment.glMajorVersion >= 2)
				glslVersion = 100;
			else
				throw std::runtime_error("This version of OpenGL ES does not support shaders");
		}
		else
		{
			if (glVersion >= 330)
				glslVersion = glVersion;
			else if (glVersion >= 320)
				glslVersion = 150;
			else if (glVersion >= 310)
				glslVersion = 140;
			else if (glVersion >= 300)
				glslVersion = 130;
			else if (glVersion >= 210)
				glslVersion = 120;
			else if (glVersion >= 200)
				glslVersion = 110;
			else
				throw std::runtime_error("This version of OpenGL does not support shaders");
		}

		// Header
		Append("#version ");
		Append(glslVersion);
		if (m_environment.glES)
			Append(" es");

		AppendLine();
		AppendLine();

		// Comments
		if (m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
		{
			std::string fileTitle;

			switch (m_currentState->stage)
			{
				case ShaderStageType::Compute: fileTitle += "compute shader - "; break;
				case ShaderStageType::Fragment: fileTitle += "fragment shader - "; break;
				case ShaderStageType::Vertex: fileTitle += "vertex shader - "; break;
			}

			fileTitle += "this file was generated by NZSL compiler (Nazara Shading Language)";

			AppendComment(fileTitle);
			AppendLine();
		}

		// Extensions

		tsl::ordered_set<std::string_view> requiredExtensions = m_currentState->previsitor.requiredExtensions;

		bool hasConservativeDepth = false;
		bool hasEarlyFragmentTests = false;
		for (GlslCapability capability : m_currentState->previsitor.capabilities)
		{
			switch (capability)
			{
				case GlslCapability::None:
					break;

				case GlslCapability::ConservativeDepth:
				{
					if (!m_environment.glES)
					{
						if (glslVersion >= 420)
							hasConservativeDepth = true;
						else if (m_environment.extCallback && m_environment.extCallback("GL_ARB_conservative_depth"))
						{
							requiredExtensions.emplace("GL_ARB_conservative_depth");
							hasConservativeDepth = true;
						}
					}
					else
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_EXT_conservative_depth"))
						{
							requiredExtensions.emplace("GL_EXT_conservative_depth");
							hasConservativeDepth = true;
						}
					}
					break;
				}

				case GlslCapability::EarlyFragmentTests:
				{
					if (m_environment.glES)
					{
						if (glslVersion >= 310)
							hasEarlyFragmentTests = true;
					}
					else
					{
						if (glslVersion >= 420)
							hasEarlyFragmentTests = true;
						else if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_image_load_store"))
						{
							requiredExtensions.emplace("GL_ARB_shader_image_load_store");
							hasEarlyFragmentTests = true;
						}
					}
					break;
				}

				case GlslCapability::Float64:
				{
					if (m_environment.glES)
						throw std::runtime_error("OpenGL ES does not support fp64");
					else if (glslVersion < 400)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_gpu_shader_fp64"))
							requiredExtensions.emplace("GL_ARB_gpu_shader_fp64");
						else
							throw std::runtime_error("this version of OpenGL does not support fp64");
					}
					break;
				}

				case GlslCapability::ImageSize:
				{
					if (m_environment.glES)
					{
						if (glslVersion < 310)
							throw std::runtime_error("this version of OpenGL ES does not support imageSize");
					}
					else if (glslVersion < 430)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_image_size"))
							requiredExtensions.emplace("GL_ARB_shader_image_size");
						else
							throw std::runtime_error("this version of OpenGL does not support imageSize");
					}

					break;
				}

				case GlslCapability::ShaderDrawParameters_BaseInstance:
				{
					if (m_environment.glES)
						m_currentState->hasDrawParametersBaseInstanceUniform = true;
					else if (glslVersion < 460)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_draw_parameters"))
							requiredExtensions.emplace("GL_ARB_shader_draw_parameters");
						else
							m_currentState->hasDrawParametersBaseInstanceUniform = true;
					}

					break;
				}

				case GlslCapability::ShaderDrawParameters_BaseVertex:
				{
					if (m_environment.glES)
						m_currentState->hasDrawParametersBaseVertexUniform = true;
					else if (glslVersion < 460)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_draw_parameters"))
							requiredExtensions.emplace("GL_ARB_shader_draw_parameters");
						else
							m_currentState->hasDrawParametersBaseVertexUniform = true;
					}

					break;
				}

				case GlslCapability::ShaderDrawParameters_DrawIndex:
				{
					if (m_environment.glES)
						m_currentState->hasDrawParametersDrawIndexUniform = true;
					else if (glslVersion < 460)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_draw_parameters"))
							requiredExtensions.emplace("GL_ARB_shader_draw_parameters");
						else
							m_currentState->hasDrawParametersDrawIndexUniform = true;
					}

					break;
				}

				case GlslCapability::ShaderIntegerMix:
				{
					if ((m_environment.glES && glslVersion >= 310) || (!m_environment.glES && glslVersion >= 450))
						m_currentState->hasIntegerMix = true;
					else if (m_environment.extCallback && m_environment.extCallback("GL_EXT_shader_integer_mix"))
					{
						requiredExtensions.emplace("GL_EXT_shader_integer_mix");
						m_currentState->hasIntegerMix = true;
					}
					break;
				}

				case GlslCapability::SSBO:
				{
					if (m_environment.glES)
					{
						if (glslVersion < 310)
							throw std::runtime_error("this version of OpenGL ES does not support SSBO");
					}
					else if (glslVersion < 430)
					{
						if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shader_storage_buffer_object"))
							requiredExtensions.emplace("GL_ARB_shader_storage_buffer_object");
						else
							throw std::runtime_error("this version of OpenGL does not support SSBO");
					}

					break;
				}

				case GlslCapability::Texture1D:
				{
					if (m_environment.glES)
						throw std::runtime_error("OpenGL ES does not support 1D textures");

					break;
				}
			}
		}

		if ((m_currentState->hasDrawParametersBaseInstanceUniform || m_currentState->hasDrawParametersBaseVertexUniform || m_currentState->hasDrawParametersDrawIndexUniform) && !m_environment.allowDrawParametersUniformsFallback)
			throw std::runtime_error("draw parameters are used but not supported and fallback uniforms are disabled, cannot continue");

		if (m_environment.glES)
		{
			// GLSL ES doesn't support explicit uniform binding nor varying locations before 3.1
			if (glslVersion < 310)
			{
				m_currentState->requiresExplicitUniformBinding = true;
				m_currentState->supportsVaryingLocations = false;
			}
		}
		else
		{
			// GL_ARB_shading_language_420pack (required for layout(binding = X))
			if (glslVersion < 420)
			{
				if (m_environment.extCallback && m_environment.extCallback("GL_ARB_shading_language_420pack"))
					requiredExtensions.emplace("GL_ARB_shading_language_420pack");
				else
					m_currentState->requiresExplicitUniformBinding = true;
			}

			// GL_ARB_separate_shader_objects (required for layout(location = X))
			if (glslVersion < 410)
			{
				if (m_environment.extCallback && m_environment.extCallback("GL_ARB_separate_shader_objects"))
					requiredExtensions.emplace("GL_ARB_separate_shader_objects");
				else
					m_currentState->supportsVaryingLocations = false;
			}
		}

		if (!requiredExtensions.empty())
		{
			for (std::string_view ext : requiredExtensions)
				AppendLine("#extension ", ext, " : require");

			AppendLine();
		}

		if (m_environment.glES)
		{
			AppendLine("precision highp int;");
			AppendLine("#if GL_FRAGMENT_PRECISION_HIGH");
			AppendLine("precision highp float;");
			for (const Ast::ExpressionType& exprType : m_currentState->previsitor.requiredPrecisionQualifiers)
				AppendLine("precision highp ", exprType, ";");
			AppendLine("#else");
			AppendLine("precision mediump float;");
			for (const Ast::ExpressionType& exprType : m_currentState->previsitor.requiredPrecisionQualifiers)
				AppendLine("precision mediump ", exprType, ";");
			AppendLine("#endif");
			AppendLine();
		}

		if (m_currentState->hasDrawParametersBaseInstanceUniform || m_currentState->hasDrawParametersBaseVertexUniform || m_currentState->hasDrawParametersDrawIndexUniform)
		{
			if (m_currentState->hasDrawParametersBaseInstanceUniform)
				AppendLine("uniform int ", s_glslWriterShaderDrawParametersBaseInstanceName, ";");

			if (m_currentState->hasDrawParametersBaseVertexUniform)
				AppendLine("uniform int ", s_glslWriterShaderDrawParametersBaseVertexName, ";");

			if (m_currentState->hasDrawParametersDrawIndexUniform)
				AppendLine("uniform int ", s_glslWriterShaderDrawParametersDrawIndexName, ";");

			AppendLine();
		}

		// Handle layouts
		if (m_currentState->stage == ShaderStageType::Compute)
		{
			if (m_currentState->previsitor.entryPoint->workgroupSize.HasValue())
			{
				const Vector3u32& workgroupSize = m_currentState->previsitor.entryPoint->workgroupSize.GetResultingValue();
				AppendLine("layout(local_size_x = ", workgroupSize.x(), ", local_size_y = ", workgroupSize.y(), ", local_size_z = ", workgroupSize.z(), ") in;");
				AppendLine();
			}
		}
		else if (m_currentState->stage == ShaderStageType::Fragment)
		{
			// Conservative depth
			if (m_currentState->previsitor.entryPoint->depthWrite.HasValue())
			{
				if (hasConservativeDepth)
				{
					switch (m_currentState->previsitor.entryPoint->depthWrite.GetResultingValue())
					{
						case Ast::DepthWriteMode::Greater:   AppendLine("layout (depth_greater) out float gl_FragDepth;"); break;
						case Ast::DepthWriteMode::Less:      AppendLine("layout (depth_less) out float gl_FragDepth;"); break;
						case Ast::DepthWriteMode::Replace:   AppendLine("layout (depth_any) out float gl_FragDepth;"); break;
						case Ast::DepthWriteMode::Unchanged: AppendLine("layout (depth_unchanged) out float gl_FragDepth;"); break;
					}

					AppendLine();
				}
			}

			// Early fragment tests
			if (m_currentState->previsitor.entryPoint->earlyFragmentTests.HasValue() && m_currentState->previsitor.entryPoint->earlyFragmentTests.GetResultingValue())
			{
				if (hasEarlyFragmentTests)
				{
					AppendLine("layout(early_fragment_tests) in;");
					AppendLine();
				}
			}
		}

		if (m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
		{
			AppendLine("// header end");
			AppendLine();
		}
	}

	void GlslWriter::AppendLine(std::string_view txt)
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		if (txt.empty() && m_currentState->streamEmptyLine > 1)
			return;

		m_currentState->stream << txt << '\n';
		m_currentState->streamEmptyLine++;
	}

	template<typename... Args>
	void GlslWriter::AppendLine(Args&&... params)
	{
		(Append(std::forward<Args>(params)), ...);
		AppendLine();
	}

	template<typename T>
	void GlslWriter::AppendValue(const T& value)
	{
		if constexpr (IsVector_v<T>)
		{
			if constexpr (std::is_same_v<typename T::Base, bool>)
				Append("b"); //< bvec
			else if constexpr (std::is_same_v<typename T::Base, double>)
				Append("d"); //< dvec
			else if constexpr (std::is_same_v<typename T::Base, std::int32_t>)
				Append("i"); //< ivec
			else if constexpr (std::is_same_v<typename T::Base, std::uint32_t>)
				Append("u"); //< uvec
		}

		if constexpr (std::is_same_v<T, Ast::NoValue>)
			throw std::runtime_error("invalid type (value expected)");
		else if constexpr (Ast::IsLiteral_v<T>)
			throw std::runtime_error("unexpected untyped");
		else if constexpr (std::is_same_v<T, std::string>)
			throw std::runtime_error("unexpected string literal");
		else if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, std::vector<bool>::reference>)
			Append((value) ? "true" : "false");
		else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, float>)
		{
			if (std::isinf(value) || std::isnan(value))
			{
				Append("(");

				if (std::isinf(value))
					AppendValue(value > T(0.0) ? T{ 1 } : T{ -1 });
				else
					AppendValue(T{ 0 });

				Append(" / ");
				AppendValue(T{ 0 });
				Append(")");
			}
			else
			{
				Append(Ast::ToString(value));
				if constexpr (std::is_same_v<T, double>)
					Append("lf");
			}
		}
		else if constexpr (std::is_same_v<T, std::int32_t> || std::is_same_v<T, std::uint32_t>)
		{
			Append(Ast::ToString(value));
			if constexpr (std::is_same_v<T, std::uint32_t>)
				Append("u");
		}
		else if constexpr (IsVector_v<T>)
		{
			Append("vec", T::Dimensions, "(");
			for (std::size_t i = 0; i < T::Dimensions; ++i)
			{
				if (i != 0)
					Append(", ");

				AppendValue(value[i]);
			}

			Append(")");
		}
		else
			static_assert(Nz::AlwaysFalse<T>(), "non-exhaustive visitor");
	}

	void GlslWriter::AppendModuleComments(const Ast::Module& module)
	{
		const auto& metadata = *module.metadata;

		if (m_currentState->backendParameters.debugLevel >= DebugLevel::Regular)
		{
			const SourceLocation& rootLocation = module.rootNode->sourceLocation;

			AppendComment("NZSL version: " + Version::ToString(metadata.langVersion));
			if (rootLocation.file)
			{
				AppendComment("from " + *rootLocation.file);
				if (m_currentState->backendParameters.debugLevel >= DebugLevel::Full)
				{
					// Try to embed source code
					std::ifstream file(Nz::Utf8Path(*rootLocation.file));
					if (file)
					{
						AppendLine("#if 0 // Module source code");
						AppendLine();

						std::string line;
						while (std::getline(file, line))
							AppendLine(line);

						AppendLine();
						AppendLine("#endif // Module source code");
						AppendLine();
					}
				}
			}
		}

		if (!metadata.author.empty())
			AppendComment("Author: " + metadata.author);

		if (!metadata.description.empty())
			AppendComment("Description: " + metadata.description);

		if (!metadata.license.empty())
			AppendComment("License: " + metadata.license);
	}

	void GlslWriter::AppendStatementList(std::vector<Ast::StatementPtr>& statements)
	{
		bool first = true;
		for (const Ast::StatementPtr& statement : statements)
		{
			if (statement->GetType() == Ast::NodeType::NoOpStatement)
				continue;

			if (!first)
				AppendLine();

			statement->Visit(*this);

			first = false;
		}
	}

	void GlslWriter::AppendVariableDeclaration(const Ast::ExpressionType& varType, const std::string& varName)
	{
		if (Ast::IsArrayType(varType) || Ast::IsDynArrayType(varType))
			AppendArray(varType, varName);
		else
		{
			if (IsTextureType(varType))
			{
				const Ast::TextureType& textureType = std::get<Ast::TextureType>(varType);
				switch (textureType.accessPolicy)
				{
					case AccessPolicy::ReadOnly:  Append("readonly "); break;
					case AccessPolicy::ReadWrite: break;
					case AccessPolicy::WriteOnly: Append("writeonly "); break;
				}
			}

			Append(varType, " ", varName);
		}
	}

	void GlslWriter::EnterScope()
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		AppendLine("{");
		m_currentState->indentLevel++;
	}

	void GlslWriter::LeaveScope(bool skipLine)
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		m_currentState->indentLevel--;
		AppendLine();

		if (skipLine)
			AppendLine("}");
		else
			Append("}");
	}

	void GlslWriter::HandleEntryPoint(Ast::DeclareFunctionStatement& node)
	{
		HandleInOut();
		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);
		AppendLine("void main()");
		EnterScope();
		{
			if (!m_currentState->inputFields.empty())
			{
				assert(!node.parameters.empty());

				auto& parameter = node.parameters.front();
				RegisterVariable(*parameter.varIndex, parameter.name);

				assert(IsStructType(parameter.type.GetResultingValue()));
				std::size_t structIndex = std::get<Ast::StructType>(parameter.type.GetResultingValue()).structIndex;
				const auto& structData = Nz::Retrieve(m_currentState->structs, structIndex);

				AppendLine(structData.nameOverride, " ", parameter.name, ";");
				for (const auto& [memberName, targetName] : m_currentState->inputFields)
					AppendLine(parameter.name, ".", memberName, " = ", targetName, ";");

				AppendLine();
			}

			// Output struct is handled on return node
			m_currentState->isInEntryPoint = true;

			AppendStatementList(node.statements);

			m_currentState->isInEntryPoint = false;
		}
		LeaveScope();
	}

	void GlslWriter::HandleInOut()
	{
		auto AppendInOut = [this](bool in, const State::StructData& structData, std::vector<State::InOutField>& fields, std::string_view targetPrefix)
		{
			bool empty = true;

			for (const auto& member : structData.desc->members)
			{
				if (member.cond.HasValue() && !member.cond.GetResultingValue())
					continue;

				if (member.builtin.HasValue())
				{
					auto it = LangData::s_builtinData.find(member.builtin.GetResultingValue());
					assert(it != LangData::s_builtinData.end());

					const LangData::BuiltinData& builtin = it->second;
					if (!builtin.compatibleStages.Test(m_currentState->stage))
						continue; //< This builtin is not active in this stage, skip it

					fields.push_back({
						member.name,
						it->first
					});
				}
				else
				{
					if (empty && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
						AppendCommentSection((in) ? "Inputs" : "Outputs");

					std::string varName = std::string(targetPrefix) + member.name;

					auto WriteVariable = [&](auto&&... arg)
					{
						if (member.interp.HasValue())
							Append(member.interp.GetResultingValue(), " ");

						Append((in) ? "in" : "out", " ");
						AppendVariableDeclaration(member.type.GetResultingValue(), varName);
						AppendLine(";", arg...);
					};

					if (member.locationIndex.HasValue())
					{
						bool isSupported = m_currentState->supportsVaryingLocations
						                || (in && m_currentState->stage == nzsl::ShaderStageType::Vertex)
						                || (!in && m_currentState->stage == nzsl::ShaderStageType::Fragment);

						if (isSupported)
						{
							Append("layout(location = ");
							Append(member.locationIndex.GetResultingValue());
							Append(") ");

							WriteVariable();
						}
						else
						{
							std::string originalName = std::move(varName);
							varName = std::string(s_glslWriterVaryingPrefix) + std::to_string(member.locationIndex.GetResultingValue());
							WriteVariable(" // ", originalName);
						}
					}
					else
						WriteVariable();

					fields.push_back({
						member.name,
						varName
					});

					empty = false;
				}
			}

			if (!empty)
				AppendLine();
		};

		const Ast::DeclareFunctionStatement& node = *m_currentState->previsitor.entryPoint;

		if (!node.parameters.empty())
		{
			assert(node.parameters.size() == 1);
			auto& parameter = node.parameters.front();
			assert(std::holds_alternative<Ast::StructType>(parameter.type.GetResultingValue()));
			std::size_t inputStructIndex = std::get<Ast::StructType>(parameter.type.GetResultingValue()).structIndex;

			const auto& inputStruct = Nz::Retrieve(m_currentState->structs, inputStructIndex);
			AppendInOut(true, inputStruct, m_currentState->inputFields, s_glslWriterInputPrefix);
		}

		if (m_currentState->stage == ShaderStageType::Vertex && m_environment.flipYPosition)
		{
			AppendLine("uniform float ", s_glslWriterFlipYUniformName, ";");
			AppendLine();
		}

		if (node.returnType.HasValue() && !IsNoType(node.returnType.GetResultingValue()))
		{
			assert(std::holds_alternative<Ast::StructType>(node.returnType.GetResultingValue()));
			std::size_t outputStructIndex = std::get<Ast::StructType>(node.returnType.GetResultingValue()).structIndex;
			const auto& outputStruct = Nz::Retrieve(m_currentState->structs, outputStructIndex);

			AppendInOut(false, outputStruct, m_currentState->outputFields, s_glslWriterOutputPrefix);
		}
	}

	void GlslWriter::HandleSourceLocation(const SourceLocation& sourceLocation, DebugLevel requiredLevel)
	{
		if (m_currentState->backendParameters.debugLevel < requiredLevel)
			return;

		if (!sourceLocation.IsValid())
			return;

		std::string_view file;
		if (sourceLocation.file)
			file = *sourceLocation.file;
		else
			file = "unknown";

		AppendLine("// @", file, ":", sourceLocation.startLine, ":", sourceLocation.startColumn);
	}

	void GlslWriter::RegisterConstant(std::size_t constIndex, std::string constName)
	{
		assert(m_currentState->constantNames.find(constIndex) == m_currentState->constantNames.end());
		m_currentState->constantNames.emplace(constIndex, std::move(constName));
	}

	void GlslWriter::RegisterStruct(std::size_t structIndex, Ast::StructDescription* desc, std::string structName)
	{
		assert(m_currentState->structs.find(structIndex) == m_currentState->structs.end());
		State::StructData structData;
		structData.desc = desc;
		structData.nameOverride = std::move(structName);

		m_currentState->structs.emplace(structIndex, std::move(structData));
	}

	void GlslWriter::RegisterVariable(std::size_t varIndex, std::string varName)
	{
		assert(m_currentState->variableNames.find(varIndex) == m_currentState->variableNames.end());
		m_currentState->variableNames.emplace(varIndex, std::move(varName));
	}

	void GlslWriter::ScopeVisit(Ast::Statement& node)
	{
		if (node.GetType() != Ast::NodeType::ScopedStatement)
		{
			EnterScope();
			node.Visit(*this);
			LeaveScope(true);
		}
		else
			node.Visit(*this);
	}

	void GlslWriter::Visit(Ast::ExpressionPtr& expr, bool encloseIfRequired)
	{
		bool enclose = encloseIfRequired && (GetExpressionCategory(*expr) == Ast::ExpressionCategory::Temporary);

		if (enclose)
			Append("(");

		expr->Visit(*this);

		if (enclose)
			Append(")");
	}

	void GlslWriter::Visit(Ast::AccessFieldExpression& node)
	{
		Visit(node.expr, true);

		const Ast::ExpressionType* exprType = GetExpressionType(*node.expr);
		NazaraUnused(exprType);
		assert(exprType);
		assert(IsStructAddressible(*exprType));

		std::size_t structIndex = Ast::ResolveStructIndex(*exprType);
		assert(structIndex != std::numeric_limits<std::size_t>::max());

		const auto& structData = Nz::Retrieve(m_currentState->structs, structIndex);

		std::uint32_t remainingIndices = node.fieldIndex;
		for (const auto& member : structData.desc->members)
		{
			if (member.cond.HasValue() && !member.cond.GetResultingValue())
				continue;

			if (remainingIndices == 0)
			{
				Append(".", member.name);
				break;
			}

			remainingIndices--;
		}
	}

	void GlslWriter::Visit(Ast::AccessIdentifierExpression& node)
	{
		Visit(node.expr, true);

		const Ast::ExpressionType* exprType = GetExpressionType(*node.expr);
		NazaraUnused(exprType);
		assert(exprType);
		assert(IsStructAddressible(*exprType));

		for (const auto& identifierEntry : node.identifiers)
			Append(".", identifierEntry.identifier);
	}

	void GlslWriter::Visit(Ast::AccessIndexExpression& node)
	{
		Visit(node.expr, true);

		const Ast::ExpressionType* exprType = GetExpressionType(*node.expr);
		NazaraUnused(exprType);
		assert(exprType);
		assert(!IsStructAddressible(*exprType));

		assert(node.indices.size() == 1);

		// Array access
		Append("[");
		Visit(node.indices.front());
		Append("]");
	}

	void GlslWriter::Visit(Ast::AssignExpression& node)
	{
		// Special case, GLSL modulo on floating point requires a call to the mod intrinsic
		if (node.op == Ast::AssignType::CompoundModulo)
		{
			bool isFmod = false;
			if (IsPrimitiveType(*node.cachedExpressionType))
			{
				Ast::PrimitiveType primitiveType = std::get<Ast::PrimitiveType>(*node.cachedExpressionType);
				if (primitiveType == Ast::PrimitiveType::Float32 || primitiveType == Ast::PrimitiveType::Float64)
					isFmod = true;
			}
			else if (IsVectorType(*node.cachedExpressionType))
			{
				Ast::PrimitiveType primitiveType = std::get<Ast::VectorType>(*node.cachedExpressionType).type;
				if (primitiveType == Ast::PrimitiveType::Float32 || primitiveType == Ast::PrimitiveType::Float64)
					isFmod = true;
			}
			else
				throw std::runtime_error("unexpected type for modulo");

			if (isFmod)
			{
				node.left->Visit(*this);
				Append(" = mod(");
				node.left->Visit(*this);
				Append(", ");
				Visit(node.right);
				Append(")");

				return; //< prevent normal generation
			}
		}

		node.left->Visit(*this);

		switch (node.op)
		{
			case Ast::AssignType::Simple:             Append(" = "); break;
			case Ast::AssignType::CompoundAdd:        Append(" += "); break;
			case Ast::AssignType::CompoundDivide:     Append(" /= "); break;
			case Ast::AssignType::CompoundModulo:     Append(" %= "); break;
			case Ast::AssignType::CompoundMultiply:   Append(" *= "); break;
			case Ast::AssignType::CompoundLogicalAnd: Append(" &&= "); break;
			case Ast::AssignType::CompoundLogicalOr:  Append(" ||= "); break;
			case Ast::AssignType::CompoundSubtract:   Append(" -= "); break;
		}

		node.right->Visit(*this);
	}

	void GlslWriter::Visit(Ast::BinaryExpression& node)
	{
		switch (node.op)
		{
			case Ast::BinaryType::CompEq:
			case Ast::BinaryType::CompNe:
			case Ast::BinaryType::CompGe:
			case Ast::BinaryType::CompGt:
			case Ast::BinaryType::CompLe:
			case Ast::BinaryType::CompLt:
			{
				if (IsVectorType(*node.cachedExpressionType))
				{
					constexpr auto s_vecComparison = frozen::make_unordered_map<Ast::BinaryType, std::string_view>({
						{ Ast::BinaryType::CompEq, "equal" },
						{ Ast::BinaryType::CompNe, "notEqual" },
						{ Ast::BinaryType::CompGe, "greaterThanEqual" },
						{ Ast::BinaryType::CompGt, "greaterThan" },
						{ Ast::BinaryType::CompLe, "lessThanEqual" },
						{ Ast::BinaryType::CompLt, "lessThan" }
					});

					auto it = s_vecComparison.find(node.op);
					assert(it != s_vecComparison.end());

					Append(it->second, "(");
					Visit(node.left);
					Append(", ");
					Visit(node.right, true);
					Append(")");
					return;
				}

				break;
			}

			case Ast::BinaryType::Modulo:
			{
				// Special case, GLSL modulo on floating point requires a call to the mod intrinsic
				auto BuildFmod = [&]
				{
					Append("mod(");
					Visit(node.left);
					Append(", ");
					Visit(node.right);
					Append(")");
				};

				if (IsPrimitiveType(*node.cachedExpressionType))
				{
					Ast::PrimitiveType primitiveType = std::get<Ast::PrimitiveType>(*node.cachedExpressionType);
					if (primitiveType == Ast::PrimitiveType::Float32 || primitiveType == Ast::PrimitiveType::Float64)
						return BuildFmod();
				}
				else if (IsVectorType(*node.cachedExpressionType))
				{
					const Ast::VectorType& vecType = std::get<Ast::VectorType>(*node.cachedExpressionType);
					Ast::PrimitiveType primitiveType = vecType.type;
					if (primitiveType == Ast::PrimitiveType::Float32 || primitiveType == Ast::PrimitiveType::Float64)
					{
						// Special case: primitive % vector, this isn't supported by mod intrinsic, turn primitive into a vec
						if (IsPrimitiveType(*node.left->cachedExpressionType))
						{
							Append("mod(");
							Append(vecType, "(");
							Visit(node.left);
							Append("), ");
							Visit(node.right);
							Append(")");
							return;
						}

						return BuildFmod();
					}
				}
				else
					throw std::runtime_error("unexpected type for modulo");

				break;
			}

			default:
				break;
		}

		Visit(node.left, true);

		switch (node.op)
		{
			case Ast::BinaryType::Add:       Append(" + "); break;
			case Ast::BinaryType::Subtract:  Append(" - "); break;
			case Ast::BinaryType::Multiply:  Append(" * "); break;
			case Ast::BinaryType::Divide:    Append(" / "); break;
			case Ast::BinaryType::Modulo:    Append(" % "); break;

			case Ast::BinaryType::CompEq:    Append(" == "); break;
			case Ast::BinaryType::CompGe:    Append(" >= "); break;
			case Ast::BinaryType::CompGt:    Append(" > ");  break;
			case Ast::BinaryType::CompLe:    Append(" <= "); break;
			case Ast::BinaryType::CompLt:    Append(" < ");  break;
			case Ast::BinaryType::CompNe:    Append(" != "); break;

			case Ast::BinaryType::LogicalAnd: Append(" && "); break;
			case Ast::BinaryType::LogicalOr:  Append(" || "); break;

			case Ast::BinaryType::BitwiseAnd:  Append(" & ");  break;
			case Ast::BinaryType::BitwiseOr:   Append(" | ");  break;
			case Ast::BinaryType::BitwiseXor:  Append(" ^ ");  break;
			case Ast::BinaryType::ShiftLeft:   Append(" << "); break;
			case Ast::BinaryType::ShiftRight:  Append(" >> "); break;
		}

		Visit(node.right, true);
	}

	void GlslWriter::Visit(Ast::CallFunctionExpression& node)
	{
		node.targetFunction->Visit(*this);

		Append("(");
		for (std::size_t i = 0; i < node.parameters.size(); ++i)
		{
			if (i != 0)
				Append(", ");

			node.parameters[i].expr->Visit(*this);
		}
		Append(")");
	}

	void GlslWriter::Visit(Ast::CastExpression& node)
	{
		Append(node.targetType);
		Append("(");

		bool first = true;
		for (const auto& exprPtr : node.expressions)
		{
			if (!first)
				Append(", ");

			first = false;

			exprPtr->Visit(*this);
		}

		Append(")");
	}

	void GlslWriter::Visit(Ast::ConstantArrayValueExpression& node)
	{
		AppendArray(*node.cachedExpressionType);
		m_currentState->indentLevel++;
		AppendLine("(");
		std::visit([&](auto&& vec)
		{
			using T = std::decay_t<decltype(vec)>;

			if constexpr (std::is_same_v<T, Ast::NoValue>)
				throw std::runtime_error("unexpected array of NoValue");
			else
			{
				for (std::size_t i = 0; i < vec.size(); ++i)
				{
					if (i != 0)
						AppendLine(",");

					AppendValue(vec[i]);
				}
			}
		}, node.values);
		m_currentState->indentLevel--;
		AppendLine();
		Append(")");
	}

	void GlslWriter::Visit(Ast::ConstantValueExpression& node)
	{
		std::visit([&](auto&& arg)
		{
			AppendValue(arg);
		}, node.value);
	}

	void GlslWriter::Visit(Ast::IdentifierValueExpression& node)
	{
		switch (node.identifierType)
		{
			case Ast::IdentifierType::Alias:            throw std::runtime_error("unexpected Alias identifier, shader is not properly resolved");
			case Ast::IdentifierType::ExternalBlock:    throw std::runtime_error("unexpected ExternalBlock identifier, shader is not properly resolved");
			case Ast::IdentifierType::Intrinsic:        throw std::runtime_error("unexpected Intrinsic identifier, shader is not properly resolved");
			case Ast::IdentifierType::Module:           throw std::runtime_error("unexpected Module identifier, shader is not properly resolved");
			case Ast::IdentifierType::Struct:           throw std::runtime_error("unexpected Struct identifier, shader is not properly resolved");
			case Ast::IdentifierType::Type:             throw std::runtime_error("unexpected Type identifier, shader is not properly resolved");
			case Ast::IdentifierType::Unresolved:       throw std::runtime_error("unexpected Unresolved identifier, shader is not properly resolved");

			case Ast::IdentifierType::Constant:
			{
				Append(Nz::Retrieve(m_currentState->constantNames, node.identifierIndex));
				break;
			}

			case Ast::IdentifierType::Function:
			{
				const auto& funcData = Nz::Retrieve(m_currentState->previsitor.functions, node.identifierIndex);
				Append(funcData.name);
				break;
			}

			case Ast::IdentifierType::Variable:
			{
				const std::string& varName = Nz::Retrieve(m_currentState->variableNames, node.identifierIndex);
				Append(varName);
				break;
			}
		}
	}

	void GlslWriter::Visit(Ast::IntrinsicExpression& node)
	{
		bool firstParam = true;
		bool cast = false;
		std::size_t firstParamIndex = 0;
		switch (node.intrinsic)
		{
			// Function intrinsics
			case Ast::IntrinsicType::Abs:                              Append("abs");                   break;
			case Ast::IntrinsicType::All:                              Append("all");                   break;
			case Ast::IntrinsicType::Any:                              Append("any");                   break;
			case Ast::IntrinsicType::ArcCos:                           Append("acos");                  break;
			case Ast::IntrinsicType::ArcCosh:                          Append("acosh");                 break;
			case Ast::IntrinsicType::ArcSin:                           Append("asin");                  break;
			case Ast::IntrinsicType::ArcSinh:                          Append("asinh");                 break;
			case Ast::IntrinsicType::ArcTan:                           Append("atan");                  break;
			case Ast::IntrinsicType::ArcTan2:                          Append("atan");                  break;
			case Ast::IntrinsicType::ArcTanh:                          Append("atanh");                 break;
			case Ast::IntrinsicType::AtomicAdd:                        Append("atomicAdd");             break;
			case Ast::IntrinsicType::AtomicAnd:                        Append("atomicAnd");             break;
			case Ast::IntrinsicType::AtomicCompareExchange:            Append("atomicCompSwap");        break;
			case Ast::IntrinsicType::AtomicExchange:                   Append("atomicExchange");        break;
			case Ast::IntrinsicType::AtomicMax:                        Append("atomicMax");             break;
			case Ast::IntrinsicType::AtomicMin:                        Append("atomicMin");             break;
			case Ast::IntrinsicType::AtomicOr:                         Append("atomicOr");              break;
			case Ast::IntrinsicType::AtomicSub:                        Append("atomicSub");             break;
			case Ast::IntrinsicType::AtomicXor:                        Append("atomicXor");             break;
			case Ast::IntrinsicType::Ceil:                             Append("ceil");                  break;
			case Ast::IntrinsicType::Clamp:                            Append("clamp");                 break;
			//case Ast::IntrinsicType::ControlBarrierSubgroup:           Append("subgroupBarrier");       break;
			case Ast::IntrinsicType::ControlBarrierWorkgroup:          Append("barrier");               break;
			//case Ast::IntrinsicType::ControlAndMemoryBarrierSubgroup:  Append("subgroupBarrier");       break;
			case Ast::IntrinsicType::ControlAndMemoryBarrierWorkgroup: Append("barrier");               break;
			case Ast::IntrinsicType::Cos:                              Append("cos");                   break;
			case Ast::IntrinsicType::Cosh:                             Append("cosh");                  break;
			case Ast::IntrinsicType::CrossProduct:                     Append("cross");                 break;
			case Ast::IntrinsicType::DegToRad:                         Append("radians");               break;
			case Ast::IntrinsicType::Ddx:                              Append("dFdx");                  break;
			case Ast::IntrinsicType::DdxCoarse:                        Append("dFdxCoarse");            break;
			case Ast::IntrinsicType::DdxFine:                          Append("dFdxFine");              break;
			case Ast::IntrinsicType::Ddy:                              Append("dFdy");                  break;
			case Ast::IntrinsicType::DdyCoarse:                        Append("dFdyCoarse");            break;
			case Ast::IntrinsicType::DdyFine:                          Append("dFdyFine");              break;
			case Ast::IntrinsicType::Distance:                         Append("distance");              break;
			case Ast::IntrinsicType::DotProduct:                       Append("dot");                   break;
			case Ast::IntrinsicType::Exp:                              Append("exp");                   break;
			case Ast::IntrinsicType::Exp2:                             Append("exp2");                  break;
			case Ast::IntrinsicType::Floor:                            Append("floor");                 break;
			case Ast::IntrinsicType::Fract:                            Append("fract");                 break;
			case Ast::IntrinsicType::Fwidth:                           Append("fwidth");                break;
			case Ast::IntrinsicType::FwidthCoarse:                     Append("fwidthCoarse");          break;
			case Ast::IntrinsicType::FwidthFine:                       Append("fwidthFine");            break;
			case Ast::IntrinsicType::IsInf:                            Append("isinf");                 break;
			case Ast::IntrinsicType::IsNaN:                            Append("isnan");                 break;
			case Ast::IntrinsicType::Length:                           Append("length");                break;
			case Ast::IntrinsicType::Lerp:                             Append("mix");                   break;
			case Ast::IntrinsicType::Log:                              Append("log");                   break;
			case Ast::IntrinsicType::Log2:                             Append("log2");                  break;
			case Ast::IntrinsicType::InverseSqrt:                      Append("inversesqrt");           break;
			case Ast::IntrinsicType::MatrixInverse:                    Append("inverse");               break;
			case Ast::IntrinsicType::MatrixTranspose:                  Append("transpose");             break;
			case Ast::IntrinsicType::MemoryBarrierDevice:              Append("memoryBarrier");         break;
			case Ast::IntrinsicType::MemoryBarrierStorage:             Append("memoryBarrierBuffer");   break;
			//case Ast::IntrinsicType::MemoryBarrierSubgroup:            Append("subgroupMemoryBarrier"); break;
			case Ast::IntrinsicType::MemoryBarrierTexture:             Append("memoryBarrierImage");    break;
			case Ast::IntrinsicType::MemoryBarrierWorkgroup:           Append("groupMemoryBarrier");    break;
			case Ast::IntrinsicType::Max:                              Append("max");                   break;
			case Ast::IntrinsicType::Min:                              Append("min");                   break;
			case Ast::IntrinsicType::Normalize:                        Append("normalize");             break;
			case Ast::IntrinsicType::Not:                              Append("not");                   break;
			case Ast::IntrinsicType::Pow:                              Append("pow");                   break;
			case Ast::IntrinsicType::Reflect:                          Append("reflect");               break;
			case Ast::IntrinsicType::Sin:                              Append("sin");                   break;
			case Ast::IntrinsicType::Sinh:                             Append("sinh");                  break;
			case Ast::IntrinsicType::SmoothStep:                       Append("smoothstep");            break;
			case Ast::IntrinsicType::Sqrt:                             Append("sqrt");                  break;
			case Ast::IntrinsicType::Step:                             Append("step");                  break;
			case Ast::IntrinsicType::Tan:                              Append("tan");                   break;
			case Ast::IntrinsicType::Tanh:                             Append("tanh");                  break;
			case Ast::IntrinsicType::RadToDeg:                         Append("degrees");               break;
			case Ast::IntrinsicType::Round:                            Append("round");                 break;
			case Ast::IntrinsicType::RoundEven:                        Append("roundEven");             break;
			case Ast::IntrinsicType::Sign:                             Append("sign");                  break;
			case Ast::IntrinsicType::TextureFetch:                     Append("texelFetch");            break;
			case Ast::IntrinsicType::TextureQuerySize:                 Append("imageSize");             break;
			case Ast::IntrinsicType::TextureQuerySizeLod:              Append("textureSize");           break;
			case Ast::IntrinsicType::TextureRead:                      Append("imageLoad");             break;
			case Ast::IntrinsicType::TextureSampleExplicitLod:         Append("textureLod");            break;
			case Ast::IntrinsicType::TextureSampleExplicitLodOffset:   Append("textureLodOffset");      break;
			case Ast::IntrinsicType::TextureSampleGrad:                Append("textureGrad");           break;
			case Ast::IntrinsicType::TextureSampleGradOffset:          Append("textureGradOffset");     break;
			case Ast::IntrinsicType::TextureSampleImplicitLod:         Append("texture");               break;
			case Ast::IntrinsicType::TextureSampleImplicitLodOffset:   Append("textureOffset");         break;
			case Ast::IntrinsicType::TextureWrite:                     Append("imageStore");            break;
			case Ast::IntrinsicType::Trunc:                            Append("trunc");                 break;

			case Ast::IntrinsicType::BitcastFloat32:
			case Ast::IntrinsicType::BitcastInt32:
			case Ast::IntrinsicType::BitcastUInt32:
			{
				const Ast::ExpressionType& firstParamType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));
				Ast::PrimitiveType primitiveType;
				if (IsVectorType(firstParamType))
					primitiveType = std::get<Ast::VectorType>(firstParamType).type;
				else if (IsPrimitiveType(firstParamType))
					primitiveType = std::get<Ast::PrimitiveType>(firstParamType);
				else
					throw std::runtime_error("unexpected parameter that isn't vector nor primitive on bitcast");

				switch (node.intrinsic)
				{
					case Ast::IntrinsicType::BitcastFloat32:
					{
						switch (primitiveType)
						{
							case Ast::PrimitiveType::Float32:
								node.parameters[0]->Visit(*this);
								return;

							case Ast::PrimitiveType::Int32:
								Append("intBitsToFloat");
								break;

							case Ast::PrimitiveType::UInt32:
								Append("uintBitsToFloat");
								break;

							default:
								throw std::runtime_error("unexpected input type on bitcast to f32");
						}
						break;
					}

					case Ast::IntrinsicType::BitcastInt32:
					{
						switch (primitiveType)
						{
							case Ast::PrimitiveType::Float32:
								Append("floatBitsToInt");
								break;

							case Ast::PrimitiveType::Int32:
								node.parameters[0]->Visit(*this);
								return;

							case Ast::PrimitiveType::UInt32:
								AppendArray(*node.cachedExpressionType);
								Append("(");
								node.parameters[0]->Visit(*this);
								Append(")");
								return;

							default:
								throw std::runtime_error("unexpected input type on bitcast to i32");
						}
						break;
					}

					case Ast::IntrinsicType::BitcastUInt32:
					{
						switch (primitiveType)
						{
							case Ast::PrimitiveType::Float32:
								Append("floatBitsToUint");
								break;

							case Ast::PrimitiveType::Int32:
								AppendArray(*node.cachedExpressionType);
								Append("(");
								node.parameters[0]->Visit(*this);
								Append(")");
								return;

							case Ast::PrimitiveType::UInt32:
								node.parameters[0]->Visit(*this);
								return;

							default:
								throw std::runtime_error("unexpected input type on bitcast to u32");
						}
						break;
					}

					default:
						NAZARA_UNREACHABLE();
				}
				break;
			}

			// Unsupported intrinsic (should have been transformed before)
			case Ast::IntrinsicType::BitcastSelector:
			case Ast::IntrinsicType::Clamp01:
				throw std::runtime_error("unexpected intrinsic that should have been transformed before");

			// select using mix (order of parameters)
			case Ast::IntrinsicType::Select:
			{
				//FIXME: All of this should be handled as compilation level, depending on integer mix support

				const Ast::ExpressionType& condParamType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));
				const Ast::ExpressionType& firstParamType = ResolveAlias(EnsureExpressionType(*node.parameters[1]));
				if (IsIntegerMix(node) && !m_currentState->hasIntegerMix)
				{
					if (IsVectorType(firstParamType))
					{
						const auto& targetType = ResolveAlias(EnsureExpressionType(node));
						std::size_t componentCount = std::get<Ast::VectorType>(firstParamType).componentCount;

						// Component-wise selection
						auto AppendTernary = [&](std::size_t componentIndex)
						{
							const char* componentStr = "xyzw";

							// Object selection
							Append("(");
							node.parameters[0]->Visit(*this);
							if (IsVectorType(condParamType))
								Append(".", componentStr[componentIndex]);
							Append(") ? ");
							node.parameters[1]->Visit(*this);
							Append(".", componentStr[componentIndex]);
							Append(" : ");
							node.parameters[2]->Visit(*this);
							Append(".", componentStr[componentIndex]);
						};

						Append(targetType, "(");
						for (std::size_t i = 0; i < componentCount; ++i)
						{
							if (i != 0)
								Append(", ");

							AppendTernary(i);
						}
						Append(")");
					}
					else
					{
						// Object selection
						Append("(");
						node.parameters[0]->Visit(*this);
						Append(") ? ");
						node.parameters[1]->Visit(*this);
						Append(" : ");
						node.parameters[2]->Visit(*this);
					}
				}
				else
				{
					// Beware, order of parameters has to be reversed! select(true, 1, 0) => mix(0, 1, true)
					Append("mix(");
					node.parameters[2]->Visit(*this);
					Append(", ");
					node.parameters[1]->Visit(*this);
					Append(", ");

					// GLSL requires boolean vectors when selecting vectors
					if (IsVectorType(firstParamType) && !IsVectorType(condParamType))
					{
						std::size_t componentCount = std::get<Ast::VectorType>(firstParamType).componentCount;

						Append("bvec", componentCount, "(");
						node.parameters[0]->Visit(*this);
						Append(")");
					}
					else
						node.parameters[0]->Visit(*this);

					Append(")");
				}
				return;
			}

			// sampling of depth samplers
			case Ast::IntrinsicType::TextureSampleImplicitLodDepthComp:
			{
				// Special case, GLSL expects depth comparison value as the last parameter of the sampling coordinates (if possible)
				const Ast::ExpressionType& firstParamType = EnsureExpressionType(*node.parameters[0]);
				assert(IsSamplerType(firstParamType));
				const Ast::SamplerType& samplerType = std::get<Ast::SamplerType>(firstParamType);
				assert(samplerType.depth);
				std::size_t requirementComponentCount = 0;
				switch (samplerType.dim)
				{
					case ImageType::E1D:       requirementComponentCount = 2; break;
					case ImageType::E1D_Array: requirementComponentCount = 2; break;
					case ImageType::E2D:       requirementComponentCount = 2; break;
					case ImageType::E2D_Array: requirementComponentCount = 3; break;
					case ImageType::Cubemap:   requirementComponentCount = 3; break;
					case ImageType::E3D:
						break; //< shouldn't happen
				}

				// Add depth comparison value
				requirementComponentCount++;

				assert(node.parameters.size() >= 3);

				Append("texture(");
				node.parameters[0]->Visit(*this);
				Append(", ");
				firstParam = false;

				if (requirementComponentCount <= 4)
					Append("vec", requirementComponentCount, "(");

				node.parameters[1]->Visit(*this);
				Append(", ");

				// texture with a sampler1DShadow takes a vec3 for no reason
				// "The second component of P is unused for 1D shadow lookups."
				if (samplerType.dim == ImageType::E1D)
					Append("0.0, ");

				node.parameters[2]->Visit(*this);

				firstParamIndex = 3;

				if (requirementComponentCount <= 4)
					Append(")");

				break;
			}

			// Methods
			case Ast::IntrinsicType::ArraySize:
				assert(!node.parameters.empty());
				// array.length() outputs int in GLSL, but NZSL expects uint
				Append("uint(");
				Visit(node.parameters.front(), true);
				Append(".length");
				cast = true;
				firstParamIndex = 1;
				break;
		}

		if (firstParam)
			Append("(");

		for (std::size_t i = firstParamIndex; i < node.parameters.size(); ++i)
		{
			if (!firstParam)
				Append(", ");

			firstParam = false;

			node.parameters[i]->Visit(*this);
		}
		Append(")");

		if (cast)
			Append(")");
	}

	void GlslWriter::Visit(Ast::SwizzleExpression& node)
	{
		Visit(node.expression, true);
		Append(".");

		const char* componentStr = "xyzw";
		for (std::size_t i = 0; i < node.componentCount; ++i)
			Append(componentStr[node.components[i]]);
	}

	void GlslWriter::Visit(Ast::TypeConstantExpression& node)
	{
		assert(IsPrimitiveType(node.type));
		Ast::PrimitiveType primitiveType = std::get<Ast::PrimitiveType>(node.type);

		auto AppendConstant = [&](auto&& type)
		{
			using T = std::decay_t<decltype(type)>;

			if (node.typeConstant == Ast::TypeConstant::Max)
			{
				if constexpr (std::is_same_v<T, float>)
					return Append("3.402823466e+38");
				else if constexpr (std::is_same_v<T, double>)
					return Append("1.7976931348623158e+308lf");
				else
					return AppendValue(Nz::MaxValue<T>());
			}

			if (node.typeConstant == Ast::TypeConstant::Min)
			{
				if constexpr (std::is_same_v<T, float>)
					return Append("-3.402823466e+38");
				else if constexpr (std::is_same_v<T, double>)
					return Append("-1.7976931348623158e+308lf");
				else
					return AppendValue(std::numeric_limits<T>::lowest()); //< Nz::MinValue is implemented by std::numeric_limits<T>::min() which doesn't give the value we want
			}

			if constexpr (std::is_floating_point_v<T>)
			{
				if (node.typeConstant == Ast::TypeConstant::Epsilon)
				{
					if constexpr (std::is_same_v<T, float>)
						return Append("1.192092896e-07");
					else if constexpr (std::is_same_v<T, double>)
						return Append("2.2204460492503131e-016lf");
					else
						static_assert(Nz::AlwaysFalse<T>(), "unhandled type");
				}

				if (node.typeConstant == Ast::TypeConstant::Infinity)
				{
					Append("(");
					AppendValue(T{ 1 });
					Append(" / ");
					AppendValue(T{ 0 });
					Append(")");
					return;
				}

				if (node.typeConstant == Ast::TypeConstant::MinPositive)
				{
					if constexpr (std::is_same_v<T, float>)
						return Append("1.175494351e-38");
					else if constexpr (std::is_same_v<T, double>)
						return Append("2.2250738585072014e-308lf");
					else
						static_assert(Nz::AlwaysFalse<T>(), "unhandled type");
				}

				if (node.typeConstant == Ast::TypeConstant::NaN)
				{
					Append("(");
					AppendValue(T{ 0 });
					Append(" / ");
					AppendValue(T{ 0 });
					Append(")");
					return;
				}
			}

			throw std::runtime_error("unexpected type constant with type");
		};

		switch (primitiveType)
		{
			case Ast::PrimitiveType::Float32: AppendConstant(float{}); break;
			case Ast::PrimitiveType::Float64: AppendConstant(double{}); break;
			case Ast::PrimitiveType::Int32:   AppendConstant(std::int32_t{}); break;
			case Ast::PrimitiveType::UInt32:  AppendConstant(std::uint32_t{}); break;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
			case Ast::PrimitiveType::String:
				throw std::runtime_error("unexpected primitive type");
		}
	}

	void GlslWriter::Visit(Ast::UnaryExpression& node)
	{
		switch (node.op)
		{
			case Ast::UnaryType::BitwiseNot:
				Append("~");
				break;

			case Ast::UnaryType::LogicalNot:
				Append("!");
				break;

			case Ast::UnaryType::Minus:
				Append("-");
				break;

			case Ast::UnaryType::Plus:
				Append("+");
				break;
		}

		Visit(node.expression);
	}

	void GlslWriter::Visit(Ast::BranchStatement& node)
	{
		assert(!node.isConst);

		bool first = true;
		for (const auto& statement : node.condStatements)
		{
			if (!first)
				Append("else ");

			Append("if (");
			statement.condition->Visit(*this);
			AppendLine(")");

			ScopeVisit(*statement.statement);

			first = false;
		}

		if (node.elseStatement)
		{
			AppendLine("else");

			ScopeVisit(*node.elseStatement);
		}
	}

	void GlslWriter::Visit(Ast::BreakStatement& /*node*/)
	{
		Append("break;");
	}

	void GlslWriter::Visit(Ast::ContinueStatement& /*node*/)
	{
		Append("continue;");
	}

	void GlslWriter::Visit(Ast::DeclareAliasStatement& /*node*/)
	{
		// all aliases should have been handled by sanitizer
		throw std::runtime_error("unexpected alias declaration, is shader sanitized?");
	}

	void GlslWriter::Visit(Ast::DeclareConstStatement& node)
	{
		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);

		assert(node.constIndex);
		RegisterConstant(*node.constIndex, node.name);

		AppendVariableDeclaration(node.type.GetResultingValue(), node.name);

		Append(" = ");
		node.expression->Visit(*this);
		Append(";");
	}

	void GlslWriter::Visit(Ast::DeclareExternalStatement& node)
	{
		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);

		if (!node.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
			AppendComment("external block tag: " + node.tag);

		for (const auto& externalVar : node.externalVars)
		{
			if (!externalVar.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
				AppendComment("external var tag: " + externalVar.tag);

			const Ast::ExpressionType& exprType = externalVar.type.GetResultingValue();

			bool isUniformOrStorageBuffer = IsPushConstantType(exprType) || IsStorageType(exprType) || IsUniformType(exprType);

			const char* memoryLayout = nullptr;
			if (isUniformOrStorageBuffer)
			{
				std::size_t structIndex = ResolveStructIndex(exprType);

				const auto& structInfo = Nz::Retrieve(m_currentState->structs, structIndex);
				if (structInfo.desc->layout.HasValue())
				{
					switch (structInfo.desc->layout.GetResultingValue())
					{
						case Ast::MemoryLayout::Std140: memoryLayout = "std140"; break;
						case Ast::MemoryLayout::Std430: memoryLayout = "std430"; break;
						case Ast::MemoryLayout::Scalar: memoryLayout = "scalar"; break;
					}
				}

				if (!structInfo.desc->tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
					AppendComment("struct tag: " + structInfo.desc->tag);
			}

			std::string varName = externalVar.name + m_currentState->moduleSuffix;
			if (!node.name.empty())
				varName = fmt::format("{}_{}", node.name, varName);

			if (m_currentState->reservedNames.count(varName) > 0)
			{
				unsigned int cloneIndex = 2;
				std::string candidateName;
				do
				{
					candidateName = fmt::format("{}_{}", varName, cloneIndex++);
				}
				while (m_currentState->reservedNames.count(candidateName) > 0);

				varName = std::move(candidateName);
			}

			m_currentState->reservedNames.insert(varName);

			// Layout handling
			bool hasLayout = false;
			auto BeginLayout = [&]
			{
				if (hasLayout)
					Append(", ");
				else
				{
					Append("layout(");
					hasLayout = true;
				}
			};

			auto EndLayout = [&]
			{
				if (hasLayout)
					Append(") ");
			};

			if (IsSamplerType(exprType) || IsStorageType(exprType) || IsTextureType(exprType) || IsUniformType(exprType))
			{
				if (!m_currentState->glslParameters.bindingMapping.empty())
				{
					assert(externalVar.bindingIndex.HasValue());

					std::uint64_t bindingIndex = externalVar.bindingIndex.GetResultingValue();
					std::uint64_t bindingSet;
					if (externalVar.bindingSet.HasValue())
						bindingSet = externalVar.bindingSet.GetResultingValue();
					else
						bindingSet = 0;

					auto bindingIt = m_currentState->glslParameters.bindingMapping.find(bindingSet << 32 | bindingIndex);
					if (bindingIt == m_currentState->glslParameters.bindingMapping.end())
						throw std::runtime_error("no binding found for (set=" + std::to_string(bindingSet) + ", binding=" + std::to_string(bindingIndex) + ")");

					unsigned int glslBindingIndex = bindingIt->second;

					if (!m_currentState->requiresExplicitUniformBinding)
					{
						BeginLayout();
						Append("binding = ", glslBindingIndex);
					}
					else
					{
						// Ensure name is unique
						varName += std::to_string(glslBindingIndex);

						if (IsStorageType(exprType))
							m_currentState->explicitStorageBlockBinding.emplace(std::string(s_glslWriterBlockBindingPrefix) + varName, glslBindingIndex);
						else if (IsSamplerType(exprType) || IsTextureType(exprType))
							m_currentState->explicitTextureBinding.emplace(varName, glslBindingIndex);
						else if (IsUniformType(exprType))
							m_currentState->explicitUniformBlockBinding.emplace(std::string(s_glslWriterBlockBindingPrefix) + varName, glslBindingIndex);
					}
				}
			}
			else if (IsPushConstantType(exprType) && m_currentState->glslParameters.pushConstantBinding.has_value())
			{
				if (!m_currentState->requiresExplicitUniformBinding)
				{
					BeginLayout();
					Append("binding = ", *m_currentState->glslParameters.pushConstantBinding);
				}
				else
					m_currentState->explicitUniformBlockBinding.emplace(s_glslWriterPushConstantPrefix, *m_currentState->glslParameters.pushConstantBinding);
			}

			if (IsTextureType(exprType))
			{
				const Ast::TextureType& textureType = std::get<Ast::TextureType>(exprType);
				if (textureType.format != ImageFormat::Unknown)
				{
					auto formatIt = LangData::s_imageFormats.find(textureType.format);
					assert(formatIt != LangData::s_imageFormats.end());
					if (m_environment.glES && formatIt->second.extended)
						throw std::runtime_error(fmt::format("image format {} is not supported by GLSL ES", formatIt->second.identifier));

					BeginLayout();
					Append(formatIt->second.identifier);
				}
			}

			if (memoryLayout)
			{
				BeginLayout();
				Append(memoryLayout);
			}

			EndLayout();

			// Variable declaration
			if (IsStorageType(exprType))
			{
				const Ast::StorageType& storageType = std::get<Ast::StorageType>(exprType);
				switch (storageType.accessPolicy)
				{
					case AccessPolicy::ReadOnly:  Append("readonly "); break;
					case AccessPolicy::ReadWrite: break;
					case AccessPolicy::WriteOnly: Append("writeonly "); break;
				}

				Append("buffer ");
			}
			else
				Append("uniform ");

			if (isUniformOrStorageBuffer)
			{
				if (IsPushConstantType(exprType))
					AppendLine(s_glslWriterPushConstantPrefix);
				else
				{
					Append(s_glslWriterBlockBindingPrefix);
					AppendLine(varName);
				}

				EnterScope();
				{
					std::size_t structIndex = Ast::ResolveStructIndex(exprType);
					const auto& structData = Nz::Retrieve(m_currentState->structs, structIndex);

					bool first = true;
					for (const auto& member : structData.desc->members)
					{
						if (member.cond.HasValue() && !member.cond.GetResultingValue())
							continue;

						if (!first)
							AppendLine();

						first = false;

						if (!member.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
							AppendComment("member tag: " + member.tag);

						AppendVariableDeclaration(member.type.GetResultingValue(), member.name);
						Append(";");
					}
				}
				LeaveScope(false);

				Append(" ");
				Append(varName);
			}
			else
				AppendVariableDeclaration(externalVar.type.GetResultingValue(), varName);

			AppendLine(";");

			if (isUniformOrStorageBuffer)
				AppendLine();

			assert(externalVar.varIndex);
			RegisterVariable(*externalVar.varIndex, varName);
		}
	}

	void GlslWriter::Visit(Ast::DeclareFunctionStatement& node)
	{
		assert(m_currentState && "This function should only be called while processing an AST");

		if (node.entryStage.HasValue() && m_currentState->previsitor.entryPoint != &node)
			return; //< Ignore other entry points

		assert(node.funcIndex);
		auto& funcData = Nz::Retrieve(m_currentState->previsitor.functions, node.funcIndex.value());

		// Declare functions called by this function which aren't already defined
		bool hasPredeclaration = false;
		for (std::size_t i : funcData.calledFunctions.IterBits())
		{
			if (m_currentState->declaredFunctions.UnboundedTest(i))
				continue;

			hasPredeclaration = true;

			auto& targetFunc = Nz::Retrieve(m_currentState->previsitor.functions, i);
			AppendFunctionDeclaration(*targetFunc.node, targetFunc.name, true);

			m_currentState->declaredFunctions.UnboundedSet(i);
		}

		if (hasPredeclaration)
			AppendLine();

		if (node.entryStage.HasValue())
			return HandleEntryPoint(node);

		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);

		for (const auto& parameter : node.parameters)
		{
			assert(parameter.varIndex);
			RegisterVariable(*parameter.varIndex, parameter.name);
		}

		AppendFunctionDeclaration(node, funcData.name);
		EnterScope();
		{
			AppendStatementList(node.statements);
		}
		LeaveScope();

		m_currentState->declaredFunctions.UnboundedSet(node.funcIndex.value());
	}

	void GlslWriter::Visit(Ast::DeclareOptionStatement& /*node*/)
	{
		// all options should have been handled by sanitizer
		throw std::runtime_error("unexpected option declaration, is shader sanitized?");
	}

	void GlslWriter::Visit(Ast::DeclareStructStatement& node)
	{
		std::string structName = node.description.name + m_currentState->moduleSuffix;

		assert(node.structIndex);
		RegisterStruct(*node.structIndex, &node.description, structName);

		// Don't output structs used for UBO/SSBO description
		if (m_currentState->previsitor.bufferStructs.UnboundedTest(*node.structIndex))
		{
			if (m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
				AppendComment("struct " + structName + " omitted (used as UBO/SSBO)");

			return;
		}

		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);

		if (!node.description.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
			AppendComment("struct tag: " + node.description.tag);

		Append("struct ");
		AppendLine(structName);
		EnterScope();
		{
			bool first = true;
			for (const auto& member : node.description.members)
			{
				if (member.cond.HasValue() && !member.cond.GetResultingValue())
					continue;

				if (!first)
					AppendLine();

				first = false;

				if (!member.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
					AppendComment("member tag: " + member.tag);

				AppendVariableDeclaration(member.type.GetResultingValue(), member.name);
				Append(";");
			}

			// Empty structs are not allowed in GLSL
			if (first)
				AppendLine("int dummy;");
		}
		LeaveScope(false);
		AppendLine(";");
	}

	void GlslWriter::Visit(Ast::DeclareVariableStatement& node)
	{
		assert(node.varIndex);

		std::string varName = node.varName;
		if (m_currentState->reservedNames.count(varName) > 0)
		{
			unsigned int cloneIndex = 2;
			std::string candidateName;
			do
			{
				candidateName = fmt::format("{}_{}", varName, cloneIndex++);
			} while (m_currentState->reservedNames.count(candidateName) > 0);

			varName = std::move(candidateName);
		}

		AppendVariableDeclaration(node.varType.GetResultingValue(), varName);
		RegisterVariable(*node.varIndex, std::move(varName));

		if (node.initialExpression)
		{
			Append(" = ");
			node.initialExpression->Visit(*this);
		}

		Append(";");
	}

	void GlslWriter::Visit(Ast::DeclareWorkgroupSharedStatement& node)
	{
		HandleSourceLocation(node.sourceLocation, DebugLevel::Regular);

		if (!node.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
			AppendComment("workgroup shared block tag: " + node.tag);

		for (const auto& externalVar : node.vars)
		{
			if (!externalVar.tag.empty() && m_currentState->backendParameters.debugLevel >= DebugLevel::Minimal)
				AppendComment("workgroup shared var tag: " + externalVar.tag);

			std::string varName = externalVar.name + m_currentState->moduleSuffix;
			if (!node.name.empty())
				varName = fmt::format("{}_{}", node.name, varName);

			if (m_currentState->reservedNames.count(varName) > 0)
			{
				unsigned int cloneIndex = 2;
				std::string candidateName;
				do
				{
					candidateName = fmt::format("{}_{}", varName, cloneIndex++);
				}
				while (m_currentState->reservedNames.count(candidateName) > 0);

				varName = std::move(candidateName);
			}

			m_currentState->reservedNames.insert(varName);

			// Variable declaration
			Append("shared ");
			AppendVariableDeclaration(externalVar.type.GetResultingValue(), varName);
			AppendLine(";");

			assert(externalVar.varIndex);
			RegisterVariable(*externalVar.varIndex, varName);
		}
	}

	void GlslWriter::Visit(Ast::DiscardStatement& /*node*/)
	{
		Append("discard;");
	}

	void GlslWriter::Visit(Ast::ExpressionStatement& node)
	{
		node.expression->Visit(*this);
		Append(";");
	}

	void GlslWriter::Visit(Ast::ImportStatement& /*node*/)
	{
		throw std::runtime_error("unexpected import statement, is the shader sanitized properly?");
	}

	void GlslWriter::Visit(Ast::MultiStatement& node)
	{
		AppendStatementList(node.statements);
	}

	void GlslWriter::Visit(Ast::NoOpStatement& /*node*/)
	{
		/* nothing to do */
	}

	void GlslWriter::Visit(Ast::ReturnStatement& node)
	{
		if (m_currentState->isInEntryPoint && node.returnExpr)
		{
			const Ast::ExpressionType* returnType = GetExpressionType(*node.returnExpr);
			assert(returnType);
			assert(IsStructType(*returnType));
			std::size_t structIndex = std::get<Ast::StructType>(*returnType).structIndex;
			const auto& structData = Nz::Retrieve(m_currentState->structs, structIndex);

			std::string outputStructVarName;
			if (node.returnExpr->GetType() == Ast::NodeType::IdentifierValueExpression && static_cast<Ast::IdentifierValueExpression&>(*node.returnExpr).identifierType == Ast::IdentifierType::Variable)
				outputStructVarName = Nz::Retrieve(m_currentState->variableNames, static_cast<Ast::IdentifierValueExpression&>(*node.returnExpr).identifierIndex);
			else
			{
				AppendLine();
				Append(structData.nameOverride, " ", s_glslWriterOutputVarName, " = ");
				node.returnExpr->Visit(*this);
				AppendLine(";");

				outputStructVarName = s_glslWriterOutputVarName;
			}

			AppendLine();

			for (const auto& [name, target] : m_currentState->outputFields)
			{
				bool isOutputPosition = (m_currentState->stage == ShaderStageType::Vertex && std::holds_alternative<Ast::BuiltinEntry>(target) && std::get<Ast::BuiltinEntry>(target) == Ast::BuiltinEntry::VertexPosition);

				AppendLine(target, " = ", outputStructVarName, ".", name, ";");
				if (isOutputPosition)
				{
					// https://veldrid.dev/articles/backend-differences.html
					if (m_environment.flipYPosition)
						AppendLine(target, ".y *= ", s_glslWriterFlipYUniformName, ";");

					if (m_environment.remapZPosition)
						AppendLine(target, ".z = ", target, ".z * 2.0 - ", target, ".w;");
				}
			}

			Append("return;"); //< TODO: Don't return if it's the last statement of the function
		}
		else if (node.returnExpr)
		{
			Append("return ");
			node.returnExpr->Visit(*this);
			Append(";");
		}
		else
			Append("return;");
	}

	void GlslWriter::Visit(Ast::ScopedStatement& node)
	{
		EnterScope();
		node.statement->Visit(*this);
		LeaveScope(true);
	}

	void GlslWriter::Visit(Ast::WhileStatement& node)
	{
		Append("while (");
		node.condition->Visit(*this);
		AppendLine(")");

		ScopeVisit(*node.body);
	}
}
