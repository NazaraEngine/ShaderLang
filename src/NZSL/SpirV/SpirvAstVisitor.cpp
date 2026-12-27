// Copyright (C) 2026 Jérôme "SirLynix" Leclercq (lynix680@gmail.com)
// This file is part of the "Nazara Shading Language" project
// For conditions of distribution and use, see copyright notice in Config.hpp

#include <NZSL/SpirV/SpirvAstVisitor.hpp>
#include <NazaraUtils/Algorithm.hpp>
#include <NazaraUtils/CallOnExit.hpp>
#include <NazaraUtils/StackArray.hpp>
#include <NazaraUtils/StackVector.hpp>
#include <NZSL/SpirvWriter.hpp>
#include <NZSL/SpirV/SpirvExpressionLoad.hpp>
#include <NZSL/SpirV/SpirvExpressionStore.hpp>
#include <NZSL/SpirV/SpirvGenData.hpp>
#include <NZSL/SpirV/SpirvSection.hpp>
#include <fmt/format.h>
#include <frozen/unordered_map.h>

namespace nzsl
{
	std::uint32_t SpirvAstVisitor::AllocateResultId()
	{
		return m_writer.AllocateResultId();
	}

	std::uint32_t SpirvAstVisitor::EvaluateExpression(Ast::Expression& expr)
	{
		bool wasEvaluatingPointer = m_isEvaluatingPointer;

		m_isEvaluatingPointer = false;
		expr.Visit(*this);
		m_isEvaluatingPointer = wasEvaluatingPointer;

		assert(m_resultIds.size() == 1);
		return PopResultId();
	}

	std::uint32_t SpirvAstVisitor::EvaluatePointer(Ast::Expression& expr)
	{
		bool wasEvaluatingPointer = m_isEvaluatingPointer;

		m_isEvaluatingPointer = true;
		expr.Visit(*this);
		m_isEvaluatingPointer = wasEvaluatingPointer;

		assert(m_resultIds.size() == 1);
		return PopResultId();
	}

	auto SpirvAstVisitor::GetVariable(std::size_t varIndex) const -> const SpirvVariable&
	{
		if (auto it = m_variables.find(varIndex); it != m_variables.end())
			return it->second;
		else
			return m_writer.GetExtVar(varIndex);
	}

	void SpirvAstVisitor::Visit(Ast::AccessFieldExpression& node)
	{
		HandleSourceLocation(node.sourceLocation);

		SpirvExpressionLoad accessMemberVisitor(m_writer, *this, *m_currentBlock);
		PushResultId((m_isEvaluatingPointer) ? accessMemberVisitor.EvaluatePointer(node) : accessMemberVisitor.EvaluateValue(node));
	}

	void SpirvAstVisitor::Visit(Ast::AccessIndexExpression& node)
	{
		HandleSourceLocation(node.sourceLocation);

		SpirvExpressionLoad accessMemberVisitor(m_writer, *this, *m_currentBlock);
		PushResultId((m_isEvaluatingPointer) ? accessMemberVisitor.EvaluatePointer(node) : accessMemberVisitor.EvaluateValue(node));
	}

	void SpirvAstVisitor::Visit(Ast::AssignExpression& node)
	{
		if (node.op != Ast::AssignType::Simple)
			throw std::runtime_error("unexpected assign expression (should have been removed by a previous pass)");

		std::uint32_t resultId = EvaluateExpression(*node.right);

		HandleSourceLocation(node.sourceLocation);

		SpirvExpressionStore storeVisitor(m_writer, *this, *m_currentBlock);
		storeVisitor.Store(node.left, resultId);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::Visit(Ast::BinaryExpression& node)
	{
		auto RetrieveBaseType = [](const Ast::ExpressionType& exprType)
		{
			if (IsPrimitiveType(exprType))
				return std::get<Ast::PrimitiveType>(exprType);
			else if (IsVectorType(exprType))
				return std::get<Ast::VectorType>(exprType).type;
			else if (IsMatrixType(exprType))
				return std::get<Ast::MatrixType>(exprType).type;
			else
				throw std::runtime_error("unexpected type");
		};

		const Ast::ExpressionType& resultType = *GetExpressionType(node);
		const Ast::ExpressionType& leftType = *GetExpressionType(*node.left);
		const Ast::ExpressionType& rightType = *GetExpressionType(*node.right);

		Ast::PrimitiveType leftTypeBase = RetrieveBaseType(leftType);
		//Ast::PrimitiveType rightTypeBase = RetrieveBaseType(rightType);


		std::uint32_t leftOperand = EvaluateExpression(*node.left);
		std::uint32_t rightOperand = EvaluateExpression(*node.right);
		std::uint32_t resultId = m_writer.AllocateResultId();

		HandleSourceLocation(node.sourceLocation);

		bool compositeVecLeft = false;
		bool compositeVecRight = false;
		bool swapOperands = false;
		std::uint32_t resultTypeId = m_writer.GetTypeId(resultType);

		SpirvOp op = [&]
		{
			switch (node.op)
			{
				case Ast::BinaryType::Add:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFAdd;

						case Ast::PrimitiveType::Int32:
						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpIAdd;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::Subtract:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFSub;

						case Ast::PrimitiveType::Int32:
						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpISub;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::Divide:
				case Ast::BinaryType::Modulo:
				{
					if (IsPrimitiveType(leftType) && IsVectorType(rightType))
						compositeVecLeft = true; // primitive / vec = vec
					else if (IsVectorType(leftType) && IsPrimitiveType(rightType))
						compositeVecRight = true; // vec / primitive = vec

					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return (node.op == Ast::BinaryType::Divide) ? SpirvOp::OpFDiv : SpirvOp::OpFMod;

						case Ast::PrimitiveType::Int32:
							return (node.op == Ast::BinaryType::Divide) ? SpirvOp::OpSDiv : SpirvOp::OpSMod;

						case Ast::PrimitiveType::UInt32:
							return (node.op == Ast::BinaryType::Divide) ? SpirvOp::OpUDiv : SpirvOp::OpUMod;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::Multiply:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
						{
							if (IsPrimitiveType(leftType))
							{
								// Handle float * matrix|vector as matrix|vector * float
								if (IsMatrixType(rightType))
								{
									swapOperands = true;
									return SpirvOp::OpMatrixTimesScalar;
								}
								else if (IsVectorType(rightType))
								{
									swapOperands = true;
									return SpirvOp::OpVectorTimesScalar;
								}
							}
							else if (IsPrimitiveType(rightType))
							{
								if (IsMatrixType(leftType))
									return SpirvOp::OpMatrixTimesScalar;
								else if (IsVectorType(leftType))
									return SpirvOp::OpVectorTimesScalar;
							}
							else if (IsMatrixType(leftType))
							{
								if (IsMatrixType(rightType))
									return SpirvOp::OpMatrixTimesMatrix;
								else if (IsVectorType(rightType))
									return SpirvOp::OpMatrixTimesVector;
							}
							else if (IsMatrixType(rightType))
							{
								assert(IsVectorType(leftType));
								return SpirvOp::OpVectorTimesMatrix;
							}

							return SpirvOp::OpFMul;
						}

						case Ast::PrimitiveType::Int32:
						case Ast::PrimitiveType::UInt32:
						{
							if (IsVectorType(resultType))
							{
								if (IsPrimitiveType(leftType))
									compositeVecLeft = true;
								else if (IsPrimitiveType(rightType))
									compositeVecRight = true;
							}

							return SpirvOp::OpIMul;
						}

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompEq:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Boolean:
							return SpirvOp::OpLogicalEqual;

						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdEqual;

						case Ast::PrimitiveType::Int32:
						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpIEqual;

						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompGe:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdGreaterThanEqual;

						case Ast::PrimitiveType::Int32:
							return SpirvOp::OpSGreaterThanEqual;

						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpUGreaterThanEqual;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompGt:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdGreaterThan;

						case Ast::PrimitiveType::Int32:
							return SpirvOp::OpSGreaterThan;

						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpUGreaterThan;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompLe:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdLessThanEqual;

						case Ast::PrimitiveType::Int32:
							return SpirvOp::OpSLessThanEqual;

						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpULessThanEqual;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompLt:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdLessThan;

						case Ast::PrimitiveType::Int32:
							return SpirvOp::OpSLessThan;

						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpULessThan;

						case Ast::PrimitiveType::Boolean:
						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::CompNe:
				{
					switch (leftTypeBase)
					{
						case Ast::PrimitiveType::Boolean:
							return SpirvOp::OpLogicalNotEqual;

						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							return SpirvOp::OpFOrdNotEqual;

						case Ast::PrimitiveType::Int32:
						case Ast::PrimitiveType::UInt32:
							return SpirvOp::OpINotEqual;

						case Ast::PrimitiveType::String:
						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							break;
					}

					break;
				}

				case Ast::BinaryType::LogicalAnd:
					return SpirvOp::OpLogicalAnd;

				case Ast::BinaryType::LogicalOr:
					return SpirvOp::OpLogicalOr;

				case Ast::BinaryType::BitwiseAnd:
					return SpirvOp::OpBitwiseAnd;

				case Ast::BinaryType::BitwiseOr:
					return SpirvOp::OpBitwiseOr;

				case Ast::BinaryType::BitwiseXor:
					return SpirvOp::OpBitwiseXor;

				case Ast::BinaryType::ShiftLeft:
					return SpirvOp::OpShiftLeftLogical;

				case Ast::BinaryType::ShiftRight:
					return (leftTypeBase == Ast::PrimitiveType::Int32) ? SpirvOp::OpShiftRightArithmetic : SpirvOp::OpShiftRightLogical;
			}

			assert(false);
			throw std::runtime_error("unexpected binary operation");
		}();

		if (compositeVecLeft || compositeVecRight)
		{
			const Ast::VectorType& vecType = std::get<Ast::VectorType>(resultType);

			std::uint32_t vecTypeId = m_writer.GetTypeId(vecType);

			if (compositeVecLeft)
			{
				std::uint32_t leftAsVec = m_writer.AllocateResultId();
				m_currentBlock->AppendVariadic(SpirvOp::OpCompositeConstruct, [&](auto&& append)
				{
					append(vecTypeId);
					append(leftAsVec);

					for (std::size_t i = 0; i < vecType.componentCount; ++i)
						append(leftOperand);
				});

				leftOperand = leftAsVec;
			}

			if (compositeVecRight)
			{
				std::uint32_t rightAsVec = m_writer.AllocateResultId();
				m_currentBlock->AppendVariadic(SpirvOp::OpCompositeConstruct, [&](auto&& append)
				{
					append(vecTypeId);
					append(rightAsVec);

					for (std::size_t i = 0; i < vecType.componentCount; ++i)
						append(rightOperand);
				});

				rightOperand = rightAsVec;
			}
		}

		if (swapOperands)
			std::swap(leftOperand, rightOperand);

		m_currentBlock->Append(op, resultTypeId, resultId, leftOperand, rightOperand);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::Visit(Ast::BranchStatement& node)
	{
		assert(node.condStatements.size() == 1); //< sanitization splits multiple branches
		auto& condStatement = node.condStatements.front();

		auto mergeBlock = std::make_unique<SpirvBlock>(m_writer);
		auto contentBlock = std::make_unique<SpirvBlock>(m_writer);
		auto elseBlock = std::make_unique<SpirvBlock>(m_writer);

		std::uint32_t conditionId = EvaluateExpression(*condStatement.condition);

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpSelectionMerge, mergeBlock->GetLabelId(), SpirvSelectionControl::None);
		// FIXME: Can we use merge block directly in OpBranchConditional if no else statement?
		m_currentBlock->Append(SpirvOp::OpBranchConditional, conditionId, contentBlock->GetLabelId(), elseBlock->GetLabelId());

		m_functionBlocks.emplace_back(std::move(contentBlock));
		m_currentBlock = m_functionBlocks.back().get();

		condStatement.statement->Visit(*this);

		if (!m_currentBlock->IsTerminated())
			m_currentBlock->Append(SpirvOp::OpBranch, mergeBlock->GetLabelId());

		m_functionBlocks.emplace_back(std::move(elseBlock));
		m_currentBlock = m_functionBlocks.back().get();

		if (node.elseStatement)
			node.elseStatement->Visit(*this);

		if (!m_currentBlock->IsTerminated())
			m_currentBlock->Append(SpirvOp::OpBranch, mergeBlock->GetLabelId());

		m_functionBlocks.emplace_back(std::move(mergeBlock));
		m_currentBlock = m_functionBlocks.back().get();
	}

	void SpirvAstVisitor::Visit(Ast::BreakStatement& node)
	{
		if (!m_breakTarget)
			throw std::runtime_error("break statement outside of while");

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpBranch, *m_breakTarget);
	}

	void SpirvAstVisitor::Visit(Ast::CallFunctionExpression& node)
	{
		// Beware: order is important (evaluate parameters first then store parameters) because of function call index (parameter may contain a function call)
		Nz::StackArray<std::uint32_t> parameterIds = NazaraStackArrayNoInit(std::uint32_t, node.parameters.size());
		for (std::size_t i = 0; i < node.parameters.size(); ++i)
		{
			// Don't generate evaluate out arguments
			if (node.parameters[i].semantic == Ast::FunctionParameterSemantic::Out)
				continue;

			const auto& varType = *GetExpressionType(*node.parameters[i].expr);
			// UniformConstant types are already pointers and shouldn't be stored
			if (Ast::IsExternalPointerType(varType))
				parameterIds[i] = EvaluatePointer(*node.parameters[i].expr);
			else
				parameterIds[i] = EvaluateExpression(*node.parameters[i].expr);
		}

		std::size_t functionIndex = std::get<Ast::FunctionType>(*GetExpressionType(*node.targetFunction)).funcIndex;

		const auto& targetFunc = m_functionRetriever(functionIndex);

		const auto& funcCall = m_currentFunc->funcCalls[m_funcCallIndex++];
		for (std::size_t i = 0; i < node.parameters.size(); ++i)
		{
			auto& var = m_currentFunc->variables[funcCall.firstVarIndex + i];

			if (node.parameters[i].semantic == Ast::FunctionParameterSemantic::Out)
			{
				parameterIds[i] = var.varId;
				// Don't generate OpStore for out arguments (their value is not copied to the function)
				continue;
			}

			const auto& varType = *GetExpressionType(*node.parameters[i].expr);

			// samplers/textures types are already pointers and shouldn't be stored
			if (!Ast::IsExternalPointerType(varType))
			{
				m_currentBlock->Append(SpirvOp::OpStore, var.varId, parameterIds[i]);
				parameterIds[i] = var.varId;
			}
		}

		HandleSourceLocation(node.sourceLocation);

		std::uint32_t resultId = AllocateResultId();
		m_currentBlock->AppendVariadic(SpirvOp::OpFunctionCall, [&](auto&& appender)
		{
			appender(m_writer.GetTypeId(*Ast::GetExpressionType(node)));
			appender(resultId);
			appender(targetFunc.funcId);

			for (std::size_t i = 0; i < node.parameters.size(); ++i)
				appender(parameterIds[i]);
		});

		for (std::size_t i = 0; i < node.parameters.size(); ++i)
		{
			// Don't generate OpLoad for In arguments (they are not modified by the function)
			if (node.parameters[i].semantic == Ast::FunctionParameterSemantic::In)
				continue;

			std::uint32_t paramResultId = AllocateResultId();
			m_currentBlock->Append(SpirvOp::OpLoad, targetFunc.parameters[i].typeId, paramResultId, parameterIds[i]);
			SpirvExpressionStore storeVisitor(m_writer, *this, *m_currentBlock);
			storeVisitor.Store(node.parameters[i].expr, paramResultId);
		}

		PushResultId(resultId);
	}

	void SpirvAstVisitor::Visit(Ast::CastExpression& node)
	{
		const Ast::ExpressionType& targetExprType = node.targetType.GetResultingValue();
		if (IsPrimitiveType(targetExprType) || (IsVectorType(targetExprType) && node.expressions.size() == 1))
		{
			Ast::PrimitiveType targetBaseType;
			if (IsPrimitiveType(targetExprType))
				targetBaseType = std::get<Ast::PrimitiveType>(targetExprType);
			else
			{
				assert(IsVectorType(targetExprType));
				targetBaseType = std::get<Ast::VectorType>(targetExprType).type;
			}

			assert(node.expressions.size() == 1);
			Ast::ExpressionPtr& expression = node.expressions[0];

			assert(expression->cachedExpressionType.has_value());
			const Ast::ExpressionType& fromExprType = expression->cachedExpressionType.value();

			Ast::PrimitiveType fromBaseType;
			if (IsPrimitiveType(fromExprType))
				fromBaseType = std::get<Ast::PrimitiveType>(fromExprType);
			else
			{
				assert(IsVectorType(fromExprType));
				fromBaseType = std::get<Ast::VectorType>(fromExprType).type;
			}

			std::uint32_t fromId = EvaluateExpression(*expression);
			if (targetBaseType == fromBaseType)
				return PushResultId(fromId);

			HandleSourceLocation(node.sourceLocation);

			std::optional<SpirvOp> castOp;
			switch (targetBaseType)
			{
				case Ast::PrimitiveType::Boolean:
					throw std::runtime_error("unsupported cast to boolean");

				case Ast::PrimitiveType::Float32:
				{
					switch (fromBaseType)
					{
						case Ast::PrimitiveType::Boolean:
							throw std::runtime_error("unsupported cast from boolean");

						case Ast::PrimitiveType::Float32:
							break; //< Already handled

						case Ast::PrimitiveType::Float64:
							castOp = SpirvOp::OpFConvert;
							break;

						case Ast::PrimitiveType::Int32:
							castOp = SpirvOp::OpConvertSToF;
							break;

						case Ast::PrimitiveType::UInt32:
							castOp = SpirvOp::OpConvertUToF;
							break;

						case Ast::PrimitiveType::String:
							throw std::runtime_error("unexpected string type");

						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							throw std::runtime_error("unexpected untyped");
					}
					break;
				}

				case Ast::PrimitiveType::Float64:
				{
					switch (fromBaseType)
					{
						case Ast::PrimitiveType::Boolean:
							throw std::runtime_error("unsupported cast from boolean");

						case Ast::PrimitiveType::Float32:
							castOp = SpirvOp::OpFConvert;
							break;

						case Ast::PrimitiveType::Float64:
							break; //< Already handled

						case Ast::PrimitiveType::Int32:
							castOp = SpirvOp::OpConvertSToF;
							break;

						case Ast::PrimitiveType::UInt32:
							castOp = SpirvOp::OpConvertUToF;
							break;

						case Ast::PrimitiveType::String:
							throw std::runtime_error("unexpected string type");

						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							throw std::runtime_error("unexpected untyped");
					}
					break;
				}

				case Ast::PrimitiveType::Int32:
				{
					switch (fromBaseType)
					{
						case Ast::PrimitiveType::Boolean:
							throw std::runtime_error("unsupported cast from boolean");

						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							castOp = SpirvOp::OpConvertFToS;
							break;

						case Ast::PrimitiveType::Int32:
							break; //< Already handled

						case Ast::PrimitiveType::UInt32:
							castOp = SpirvOp::OpBitcast;
							break;

						case Ast::PrimitiveType::String:
							throw std::runtime_error("unexpected string type");

						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							throw std::runtime_error("unexpected untyped");
					}
					break;
				}

				case Ast::PrimitiveType::UInt32:
				{
					switch (fromBaseType)
					{
						case Ast::PrimitiveType::Boolean:
							throw std::runtime_error("unsupported cast from boolean");

						case Ast::PrimitiveType::Float32:
						case Ast::PrimitiveType::Float64:
							castOp = SpirvOp::OpConvertFToU;
							break;

						case Ast::PrimitiveType::Int32:
							castOp = SpirvOp::OpBitcast;
							break;

						case Ast::PrimitiveType::UInt32:
							break; //< Already handled

						case Ast::PrimitiveType::String:
							throw std::runtime_error("unexpected string type");

						case Ast::PrimitiveType::FloatLiteral:
						case Ast::PrimitiveType::IntLiteral:
							throw std::runtime_error("unexpected untyped");
					}
					break;
				}

				case Ast::PrimitiveType::String:
					throw std::runtime_error("unexpected string type");

				case Ast::PrimitiveType::FloatLiteral:
				case Ast::PrimitiveType::IntLiteral:
					throw std::runtime_error("unexpected untyped");
			}

			assert(castOp);

			std::uint32_t resultId = m_writer.AllocateResultId();
			m_currentBlock->Append(*castOp, m_writer.GetTypeId(targetExprType), resultId, fromId);

			PushResultId(resultId);
		}
		else
		{
			assert(IsArrayType(targetExprType) || IsMatrixType(targetExprType) || IsVectorType(targetExprType));
			Nz::StackVector<std::uint32_t> exprResults = NazaraStackVector(std::uint32_t, node.expressions.size());

			for (auto& exprPtr : node.expressions)
				exprResults.push_back(EvaluateExpression(*exprPtr));

			HandleSourceLocation(node.sourceLocation);

			std::uint32_t resultId = m_writer.AllocateResultId();

			m_currentBlock->AppendVariadic(SpirvOp::OpCompositeConstruct, [&](const auto& appender)
			{
				appender(m_writer.GetTypeId(targetExprType));
				appender(resultId);

				for (std::uint32_t exprResultId : exprResults)
					appender(exprResultId);
			});

			PushResultId(resultId);
		}
	}

	void SpirvAstVisitor::Visit(Ast::ConstantValueExpression& node)
	{
		PushResultId(m_writer.GetSingleConstantId(node.value));
	}

	void SpirvAstVisitor::Visit(Ast::ContinueStatement& node)
	{
		if (!m_continueTarget)
			throw std::runtime_error("continue statement outside of while");

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpBranch, *m_continueTarget);
	}

	void SpirvAstVisitor::Visit(Ast::DeclareConstStatement& /*node*/)
	{
		/* Handled by the previsitor - nothing to do */
	}

	void SpirvAstVisitor::Visit(Ast::DeclareExternalStatement& /*node*/)
	{
		/* Handled by the previsitor - nothing to do */
	}

	void SpirvAstVisitor::Visit(Ast::DeclareFunctionStatement& node)
	{
		assert(node.funcIndex);
		m_currentFunc = &m_functionRetriever(*node.funcIndex);
		m_funcCallIndex = 0;

		HandleSourceLocation(node.sourceLocation);

		m_instructions.Append(SpirvOp::OpFunction, m_currentFunc->returnTypeId, m_currentFunc->funcId, 0, m_currentFunc->funcTypeId);

		if (!m_currentFunc->parameters.empty())
		{
			assert(node.parameters.size() == m_currentFunc->parameters.size());
			for (std::size_t i = 0; i < m_currentFunc->parameters.size(); ++i)
			{
				HandleSourceLocation(node.parameters[i].sourceLocation);

				std::uint32_t paramResultId = m_writer.AllocateResultId();
				m_instructions.Append(SpirvOp::OpFunctionParameter, m_currentFunc->parameters[i].pointerTypeId, paramResultId);

				const auto& parameterType = node.parameters[i].type.GetResultingValue();
				bool isUniformConstant = Ast::IsExternalPointerType(parameterType);

				RegisterVariable(*node.parameters[i].varIndex, m_currentFunc->parameters[i].typePtr, m_currentFunc->parameters[i].typeId, paramResultId, (isUniformConstant) ? SpirvStorageClass::UniformConstant : SpirvStorageClass::Function);
			}
		}

		auto contentBlock = std::make_unique<SpirvBlock>(m_writer);
		m_currentBlock = contentBlock.get();
		NAZARA_DEFER({ m_currentBlock = nullptr; });

		m_functionBlocks.clear();
		m_functionBlocks.emplace_back(std::move(contentBlock));

		ResetSourceLocation();

		for (auto& var : m_currentFunc->variables)
		{
			HandleSourceLocation(var.sourceLocation);

			var.varId = m_writer.AllocateResultId();
			m_currentBlock->Append(SpirvOp::OpVariable, var.typeId, var.varId, SpirvStorageClass::Function);
		}

		if (m_currentFunc->entryPointData)
		{
			auto& entryPointData = *m_currentFunc->entryPointData;
			if (entryPointData.inputStruct)
			{
				auto& inputStruct = *entryPointData.inputStruct;

				std::uint32_t paramId = m_writer.AllocateResultId();
				m_currentBlock->Append(SpirvOp::OpVariable, inputStruct.pointerId, paramId, SpirvStorageClass::Function);

				for (const auto& input : entryPointData.inputs)
				{
					std::uint32_t resultId = m_writer.AllocateResultId();
					m_currentBlock->Append(SpirvOp::OpAccessChain, input.memberPointerId, resultId, paramId, input.memberIndexConstantId);
					m_currentBlock->Append(SpirvOp::OpCopyMemory, resultId, input.varId);
				}

				RegisterVariable(*node.parameters.front().varIndex, inputStruct.type, inputStruct.typeId, paramId, SpirvStorageClass::Function);
			}
		}

		HandleStatementList(node.statements);

		// Add implicit return / unreachable
		if (!m_functionBlocks.back()->IsTerminated())
			m_functionBlocks.back()->Append(node.isReturning ? SpirvOp::OpUnreachable : SpirvOp::OpReturn);

		for (std::unique_ptr<SpirvBlock>& block : m_functionBlocks)
			m_instructions.AppendSection(*block);

		m_instructions.Append(SpirvOp::OpFunctionEnd);
	}

	void SpirvAstVisitor::Visit(Ast::DeclareOptionStatement& /*node*/)
	{
		/* nothing to do */
	}

	void SpirvAstVisitor::Visit(Ast::DeclareStructStatement& /*node*/)
	{
		/* nothing to do (handled by pre-visitor) */
	}

	void SpirvAstVisitor::Visit(Ast::DeclareVariableStatement& node)
	{
		SpirvConstantCache::TypePtr typePtr = m_writer.BuildType(node.varType.GetResultingValue());
		std::uint32_t typeId = m_writer.GetTypeId(*typePtr);

		assert(node.varIndex);
		auto varIt = m_currentFunc->varIndexToVarId.find(*node.varIndex);
		std::uint32_t varId = m_currentFunc->variables[varIt->second].varId;

		RegisterVariable(*node.varIndex, std::move(typePtr), typeId, varId, SpirvStorageClass::Function);

		if (node.initialExpression)
		{
			std::uint32_t value = EvaluateExpression(*node.initialExpression);
			m_currentBlock->Append(SpirvOp::OpStore, varId, value);
		}
	}

	void SpirvAstVisitor::Visit(Ast::DeclareWorkgroupSharedStatement& /*node*/)
	{
		/* Handled by the previsitor - nothing to do */
	}

	void SpirvAstVisitor::Visit(Ast::DiscardStatement& node)
	{
		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpKill);
	}

	void SpirvAstVisitor::Visit(Ast::ExpressionStatement& node)
	{
		node.expression->Visit(*this);

		PopResultId();
	}

	void SpirvAstVisitor::Visit(Ast::IdentifierValueExpression& node)
	{
		HandleSourceLocation(node.sourceLocation);

		switch (node.identifierType)
		{
			case Ast::IdentifierType::Alias:            throw std::runtime_error("unexpected Alias identifier, shader is not properly resolved");
			case Ast::IdentifierType::ExternalBlock:    throw std::runtime_error("unexpected ExternalBlock identifier, shader is not properly resolved");
			case Ast::IdentifierType::Function:         throw std::runtime_error("unexpected Function identifier, shader is not properly resolved");
			case Ast::IdentifierType::Intrinsic:        throw std::runtime_error("unexpected Intrinsic identifier, shader is not properly resolved");
			case Ast::IdentifierType::Module:           throw std::runtime_error("unexpected Module identifier, shader is not properly resolved");
			case Ast::IdentifierType::Struct:           throw std::runtime_error("unexpected Struct identifier, shader is not properly resolved");
			case Ast::IdentifierType::Type:             throw std::runtime_error("unexpected Type identifier, shader is not properly resolved");
			case Ast::IdentifierType::Unresolved:       throw std::runtime_error("unexpected Unresolved identifier, shader is not properly resolved");

			case Ast::IdentifierType::Constant:
			{
				SpirvExpressionLoad accessMemberVisitor(m_writer, *this, *m_currentBlock);
				PushResultId((m_isEvaluatingPointer) ? accessMemberVisitor.EvaluatePointer(node) : accessMemberVisitor.EvaluateValue(node));
				break;
			}

			case Ast::IdentifierType::Variable:
			{
				SpirvExpressionLoad loadVisitor(m_writer, *this, *m_currentBlock);
				PushResultId((m_isEvaluatingPointer) ? loadVisitor.EvaluatePointer(node) : loadVisitor.EvaluateValue(node));
				break;
			}
		}
	}

	void SpirvAstVisitor::Visit(Ast::IntrinsicExpression& node)
	{
		auto it = SpirvGenData::s_intrinsicData.find(node.intrinsic);
		if (it == SpirvGenData::s_intrinsicData.end())
			throw std::runtime_error("unknown intrinsic value " + std::to_string(Nz::UnderlyingCast(node.intrinsic)));

		std::visit([&](auto&& arg)
		{
			using namespace SpirvGenData;

			using T = std::decay_t<decltype(arg)>;
			if constexpr (std::is_same_v<T, SpirvGlslStd450Op> || std::is_same_v<T, SpirvGlslStd450Selector>)
			{
				std::uint32_t glslInstructionSet = m_writer.GetExtendedInstructionSet("GLSL.std.450");

				SpirvGlslStd450Op op;
				if constexpr (std::is_same_v<T, SpirvGlslStd450Selector>)
					op = arg(node);
				else
					op = arg;

				std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));

				Nz::StackArray<std::uint32_t> parameterIds = NazaraStackArrayNoInit(std::uint32_t, node.parameters.size());
				for (std::size_t i = 0; i < node.parameters.size(); ++i)
					parameterIds[i] = EvaluateExpression(*node.parameters[i]);

				HandleSourceLocation(node.sourceLocation);

				std::uint32_t resultId = m_writer.AllocateResultId();

				m_currentBlock->AppendVariadic(SpirvOp::OpExtInst, [&](auto&& append)
				{
					append(resultTypeId);
					append(resultId);
					append(glslInstructionSet);
					append(op);

					for (std::uint32_t parameterId : parameterIds)
						append(parameterId);
				});

				PushResultId(resultId);
			}
			else if constexpr (std::is_same_v<T, SpirvOp>)
			{
				const Ast::ExpressionType& resultType = ResolveAlias(EnsureExpressionType(node));
				std::uint32_t resultTypeId;
				if (!IsNoType(resultType))
					resultTypeId = m_writer.GetTypeId(resultType);
				else
					resultTypeId = 0;

				Nz::StackArray<std::uint32_t> parameterIds = NazaraStackArrayNoInit(std::uint32_t, node.parameters.size());
				for (std::size_t i = 0; i < node.parameters.size(); ++i)
					parameterIds[i] = EvaluateExpression(*node.parameters[i]);

				std::uint32_t resultId;
				if (resultTypeId != 0)
					resultId = m_writer.AllocateResultId();
				else
					resultId = 0;

				HandleSourceLocation(node.sourceLocation);

				m_currentBlock->AppendVariadic(arg, [&](auto&& append)
				{
					if (resultTypeId != 0)
					{
						append(resultTypeId);
						assert(resultId != 0);
						append(resultId);
					}

					for (std::uint32_t parameterId : parameterIds)
						append(parameterId);
				});

				PushResultId(resultId);
			}
			else if constexpr (std::is_same_v<T, SpirvCodeGenerator>)
			{
				std::invoke(arg, this, node);
			}
			else if constexpr (std::is_same_v<T, std::monostate>)
				throw std::runtime_error("unexpected intrinsic that should have been transformed before");
			else
				static_assert(Nz::AlwaysFalse<T>(), "non-exhaustive visitor");
		}, it->second.op);
	}

	void SpirvAstVisitor::Visit(Ast::NoOpStatement& /*node*/)
	{
		// nothing to do
	}

	void SpirvAstVisitor::Visit(Ast::MultiStatement& node)
	{
		HandleStatementList(node.statements);
	}

	void SpirvAstVisitor::Visit(Ast::ReturnStatement& node)
	{
		if (node.returnExpr)
		{
			// Handle entry point return
			if (m_currentFunc->entryPointData)
			{
				auto& entryPointData = *m_currentFunc->entryPointData;
				if (entryPointData.outputStructTypeId)
				{
					std::uint32_t paramId = EvaluateExpression(*node.returnExpr);
					for (const auto& output : entryPointData.outputs)
					{
						std::uint32_t resultId = m_writer.AllocateResultId();
						m_currentBlock->Append(SpirvOp::OpCompositeExtract, output.typeId, resultId, paramId, output.memberIndex);
						m_currentBlock->Append(SpirvOp::OpStore, output.varId, resultId);
					}
				}

				HandleSourceLocation(node.sourceLocation);

				m_currentBlock->Append(SpirvOp::OpReturn);
			}
			else
			{
				HandleSourceLocation(node.sourceLocation);

				m_currentBlock->Append(SpirvOp::OpReturnValue, EvaluateExpression(*node.returnExpr));
			}
		}
		else
		{
			HandleSourceLocation(node.sourceLocation);

			m_currentBlock->Append(SpirvOp::OpReturn);
		}
	}

	void SpirvAstVisitor::Visit(Ast::ScopedStatement& node)
	{
		node.statement->Visit(*this);
	}

	void SpirvAstVisitor::Visit(Ast::SwizzleExpression& node)
	{
		const Ast::ExpressionType* swizzledExpressionType = GetExpressionType(*node.expression);
		assert(swizzledExpressionType);

		std::uint32_t exprResultId = EvaluateExpression(*node.expression);

		const Ast::ExpressionType* targetExprType = GetExpressionType(node);
		assert(targetExprType);

		HandleSourceLocation(node.sourceLocation);

		if (node.componentCount > 1)
		{
			assert(IsVectorType(*targetExprType));

			const Ast::VectorType& targetType = std::get<Ast::VectorType>(*targetExprType);

			std::uint32_t resultId = m_writer.AllocateResultId();
			if (IsVectorType(*swizzledExpressionType))
			{
				// Swizzling a vector is implemented via OpVectorShuffle using the same vector twice as operands
				m_currentBlock->AppendVariadic(SpirvOp::OpVectorShuffle, [&](const auto& appender)
				{
					appender(m_writer.GetTypeId(targetType));
					appender(resultId);
					appender(exprResultId);
					appender(exprResultId);

					for (std::size_t i = 0; i < node.componentCount; ++i)
						appender(node.components[i]);
				});
			}
			else
			{
				assert(IsPrimitiveType(*swizzledExpressionType));

				// Swizzling a primitive to a vector (a.xxx) can be implemented using OpCompositeConstruct
				m_currentBlock->AppendVariadic(SpirvOp::OpCompositeConstruct, [&](const auto& appender)
				{
					appender(m_writer.GetTypeId(targetType));
					appender(resultId);

					for (std::size_t i = 0; i < node.componentCount; ++i)
						appender(exprResultId);
				});
			}

			PushResultId(resultId);
		}
		else if (IsVectorType(*swizzledExpressionType))
		{
			assert(IsPrimitiveType(*targetExprType));
			Ast::PrimitiveType targetType = std::get<Ast::PrimitiveType>(*targetExprType);

			// Extract a single component from the vector
			assert(node.componentCount == 1);

			std::uint32_t resultId = m_writer.AllocateResultId();
			m_currentBlock->Append(SpirvOp::OpCompositeExtract, m_writer.GetTypeId(targetType), resultId, exprResultId, node.components[0]);

			PushResultId(resultId);
		}
		else
		{
			// Swizzling a primitive to itself (a.x for example), don't do anything
			assert(IsPrimitiveType(*swizzledExpressionType));
			assert(IsPrimitiveType(*targetExprType));
			assert(node.componentCount == 1);
			assert(node.components[0] == 0);

			PushResultId(exprResultId);
		}
	}

	void SpirvAstVisitor::Visit(Ast::UnaryExpression& node)
	{
		const Ast::ExpressionType* resultType = GetExpressionType(node);
		assert(resultType);

		const Ast::ExpressionType* exprType = GetExpressionType(*node.expression);
		assert(exprType);

		std::uint32_t operand = EvaluateExpression(*node.expression);

		std::uint32_t resultId = [&]
		{
			Ast::PrimitiveType basicType;
			if (IsPrimitiveType(*exprType))
				basicType = std::get<Ast::PrimitiveType>(*exprType);
			else if (IsVectorType(*exprType))
				basicType = std::get<Ast::VectorType>(*exprType).type;
			else
				throw std::runtime_error("unexpected expression type");

			SpirvOp op;
			switch (node.op)
			{
				case Ast::UnaryType::BitwiseNot:
					assert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
					op = SpirvOp::OpNot;
					break;

				case Ast::UnaryType::LogicalNot:
					assert(basicType == Ast::PrimitiveType::Boolean);
					op = SpirvOp::OpLogicalNot;
					break;

				case Ast::UnaryType::Minus:
					if (basicType == Ast::PrimitiveType::Float32 || basicType == Ast::PrimitiveType::Float64)
						op = SpirvOp::OpFNegate;
					else if (basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32)
						op = SpirvOp::OpSNegate;
					else
						throw std::runtime_error("unexpected basic type");

					break;

				case Ast::UnaryType::Plus:
					return operand;
			}

			HandleSourceLocation(node.sourceLocation);

			std::uint32_t resultId = m_writer.AllocateResultId();
			m_currentBlock->Append(op, m_writer.GetTypeId(*resultType), resultId, operand);

			return resultId;
		}();

		PushResultId(resultId);
	}

	void SpirvAstVisitor::Visit(Ast::WhileStatement& node)
	{
		assert(node.condition);
		assert(node.body);

		auto headerBlock = std::make_unique<SpirvBlock>(m_writer);
		auto bodyBlock = std::make_unique<SpirvBlock>(m_writer);
		auto mergeBlock = std::make_unique<SpirvBlock>(m_writer);
		auto continueBlock = std::make_unique<SpirvBlock>(m_writer);

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpBranch, headerBlock->GetLabelId());
		m_currentBlock = headerBlock.get();

		std::uint32_t expressionId = EvaluateExpression(*node.condition);

		SpirvLoopControl loopControl = [&]
		{
			if (node.unroll.HasValue())
			{
				switch (node.unroll.GetResultingValue())
				{
					case Ast::LoopUnroll::Always:
						// it shouldn't be possible to have this attribute as the loop gets unrolled in the sanitizer
						break;

					case Ast::LoopUnroll::Hint:
						return SpirvLoopControl::Unroll;

					case Ast::LoopUnroll::Never:
						return SpirvLoopControl::DontUnroll;
				}

				throw std::runtime_error("unexpected unroll attribute");
			}
			else
				return SpirvLoopControl::None;
		}();

		m_currentBlock->Append(SpirvOp::OpLoopMerge, mergeBlock->GetLabelId(), continueBlock->GetLabelId(), loopControl);
		m_currentBlock->Append(SpirvOp::OpBranchConditional, expressionId, bodyBlock->GetLabelId(), mergeBlock->GetLabelId());

		std::uint32_t headerLabelId = headerBlock->GetLabelId();
		std::uint32_t continueLabelId = continueBlock->GetLabelId();

		m_currentBlock = bodyBlock.get();
		m_functionBlocks.emplace_back(std::move(headerBlock));
		m_functionBlocks.emplace_back(std::move(bodyBlock));

		m_breakTarget = mergeBlock->GetLabelId();
		m_continueTarget = continueLabelId;
		{
			node.body->Visit(*this);
		}
		m_breakTarget = std::nullopt;
		m_continueTarget = std::nullopt;

		// Continue block sole purpose is to jump back to the header block
		continueBlock->Append(SpirvOp::OpBranch, headerLabelId);
		m_functionBlocks.emplace_back(std::move(continueBlock));

		// Jump to continue block
		m_currentBlock->Append(SpirvOp::OpBranch, continueLabelId);

		m_functionBlocks.emplace_back(std::move(mergeBlock));
		m_currentBlock = m_functionBlocks.back().get();
	}

	void SpirvAstVisitor::BuildArraySizeIntrinsic(const Ast::IntrinsicExpression& node)
	{
		// First parameter must be an AccessFieldExpression from the external variable to the member index
		std::uint32_t typeId = m_writer.GetTypeId(Ast::PrimitiveType::UInt32);

		if (node.parameters.size() != 1)
			throw std::runtime_error("ArraySize intrinsic: unexpected parameter count");

		const Ast::ExpressionPtr& firstParameter = node.parameters.front();
		if (firstParameter->GetType() != Ast::NodeType::AccessFieldExpression)
			throw std::runtime_error("ArraySize intrinsic: parameter is not an AccessFieldExpression");

		const Ast::AccessFieldExpression& accessField = Nz::SafeCast<const Ast::AccessFieldExpression&>(*firstParameter);
		if (accessField.expr->GetType() != Ast::NodeType::IdentifierValueExpression)
			throw std::runtime_error("ArraySize intrinsic: AccessFieldExpression target expression is not a IdentifierValueExpression");

		const Ast::IdentifierValueExpression& structIdentifier = Nz::SafeCast<const Ast::IdentifierValueExpression&>(*accessField.expr);
		if (structIdentifier.identifierType != Ast::IdentifierType::Variable)
			throw std::runtime_error("ArraySize intrinsic: AccessFieldExpression target expression identifier is not a variable");

		std::uint32_t structId = m_writer.GetExtVar(structIdentifier.identifierIndex).pointerId;

		HandleSourceLocation(node.sourceLocation);

		std::uint32_t resultId = m_writer.AllocateResultId();
		m_currentBlock->Append(SpirvOp::OpArrayLength, typeId, resultId, structId, accessField.fieldIndex);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildAtomicIntrinsic(const Ast::IntrinsicExpression& node)
	{
		NazaraAssert(node.parameters.size() == 2);

		const Ast::ExpressionType& parameterType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));
		NazaraAssert(IsPrimitiveType(parameterType));

		std::uint32_t resultTypeId = m_writer.GetTypeId(parameterType);

		Ast::PrimitiveType basicType = std::get<Ast::PrimitiveType>(parameterType);

		std::uint32_t parameterPointer = EvaluatePointer(*node.parameters[0]);
		std::uint32_t value = EvaluateExpression(*node.parameters[1]);

		SpirvOp op;
		SpirvScope scope = SpirvScope::Device;
		Nz::Flags<SpirvMemorySemantics> semantics;

		switch (node.intrinsic)
		{
			case Ast::IntrinsicType::AtomicAdd:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicIAdd;
				break;

			case Ast::IntrinsicType::AtomicAnd:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicAnd;
				break;

			case Ast::IntrinsicType::AtomicExchange:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicExchange;
				break;

			case Ast::IntrinsicType::AtomicMax:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = (basicType == Ast::PrimitiveType::Int32) ? SpirvOp::OpAtomicSMax : SpirvOp::OpAtomicUMax;
				break;

			case Ast::IntrinsicType::AtomicMin:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = (basicType == Ast::PrimitiveType::Int32) ? SpirvOp::OpAtomicSMin : SpirvOp::OpAtomicUMin;
				break;

			case Ast::IntrinsicType::AtomicOr:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicOr;
				break;

			case Ast::IntrinsicType::AtomicSub:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicISub;
				break;

			case Ast::IntrinsicType::AtomicXor:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicXor;
				break;

			default:
				NAZARA_UNREACHABLE();
		}

		std::uint32_t scopeId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(scope));
		std::uint32_t semanticsId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(static_cast<std::uint64_t>(semantics)));

		std::uint32_t resultId = m_writer.AllocateResultId();

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(op, resultTypeId, resultId, parameterPointer, scopeId, semanticsId, value);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildAtomic2Intrinsic(const Ast::IntrinsicExpression& node)
	{
		NazaraAssert(node.parameters.size() == 3);

		const Ast::ExpressionType& parameterType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));
		NazaraAssert(IsPrimitiveType(parameterType));

		std::uint32_t resultTypeId = m_writer.GetTypeId(parameterType);

		[[maybe_unused]] Ast::PrimitiveType basicType = std::get<Ast::PrimitiveType>(parameterType);

		std::uint32_t parameterPointer = EvaluatePointer(*node.parameters[0]);
		std::uint32_t value = EvaluateExpression(*node.parameters[1]);
		std::uint32_t comparator = EvaluateExpression(*node.parameters[2]);

		SpirvOp op;
		SpirvScope scope = SpirvScope::Device;
		Nz::Flags<SpirvMemorySemantics> semantics;

		switch (node.intrinsic)
		{
			case Ast::IntrinsicType::AtomicCompareExchange:
				NazaraAssert(basicType == Ast::PrimitiveType::Int32 || basicType == Ast::PrimitiveType::UInt32);
				op = SpirvOp::OpAtomicCompareExchange;
				break;

			default:
				NAZARA_UNREACHABLE();
		}

		std::uint32_t scopeId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(scope));
		std::uint32_t semanticsId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(static_cast<std::uint64_t>(semantics)));

		std::uint32_t resultId = m_writer.AllocateResultId();

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(op, resultTypeId, resultId, parameterPointer, scopeId, semanticsId, semanticsId, value, comparator);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildBitcastIntrinsic(const Ast::IntrinsicExpression& node)
	{
		NazaraAssert(node.parameters.size() == 1);

		std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));
		std::uint32_t operand = EvaluateExpression(*node.parameters[0]);

		std::uint32_t resultId = m_writer.AllocateResultId();

		HandleSourceLocation(node.sourceLocation);
		m_currentBlock->Append(SpirvOp::OpBitcast, resultTypeId, resultId, operand);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildControlBarrierIntrinsic(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 0)
			throw std::runtime_error("barrier intrinsic: unexpected parameter count");

		SpirvScope scope;
		Nz::Flags<SpirvMemorySemantics> semantics;
		switch (node.intrinsic)
		{
			/*case Ast::IntrinsicType::ControlBarrierSubgroup:
				scope = SpirvScope::Subgroup;
				break;*/

			case Ast::IntrinsicType::ControlBarrierWorkgroup:
				scope = SpirvScope::Workgroup;
				break;

			/*case Ast::IntrinsicType::ControlAndMemoryBarrierSubgroup:
				scope = SpirvScope::Subgroup;
				semantics = SpirvMemorySemantics::AcquireRelease | SpirvMemorySemantics::SubgroupMemory;
				break;*/

			case Ast::IntrinsicType::ControlAndMemoryBarrierWorkgroup:
				scope = SpirvScope::Workgroup;
				semantics = SpirvMemorySemantics::AcquireRelease | SpirvMemorySemantics::WorkgroupMemory;
				break;

			default:
				NAZARA_UNREACHABLE();
		}

		std::uint32_t scopeId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(scope));
		std::uint32_t semanticsId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(semantics));

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpControlBarrier, scopeId, scopeId, semanticsId);

		PushResultId(m_writer.GetTypeId(Ast::NoType{}));
	}

	void SpirvAstVisitor::BuildMemoryBarrierIntrinsic(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 0)
			throw std::runtime_error("barrier intrinsic: unexpected parameter count");

		SpirvScope scope;
		Nz::Flags<SpirvMemorySemantics> semantics = SpirvMemorySemantics::AcquireRelease;
		switch (node.intrinsic)
		{
			case Ast::IntrinsicType::MemoryBarrierDevice:
				scope = SpirvScope::Device;
				semantics |= SpirvMemorySemantics::AtomicCounterMemory | SpirvMemorySemantics::ImageMemory | SpirvMemorySemantics::UniformMemory | SpirvMemorySemantics::WorkgroupMemory;
				break;

			case Ast::IntrinsicType::MemoryBarrierStorage:
				scope = SpirvScope::Device;
				semantics |= SpirvMemorySemantics::UniformMemory;
				break;

			/*case Ast::IntrinsicType::MemoryBarrierSubgroup:
				scope = SpirvScope::Subgroup;
				semantics |= SpirvMemorySemantics::SubgroupMemory;
				break;*/

			case Ast::IntrinsicType::MemoryBarrierTexture:
				scope = SpirvScope::Device;
				semantics |= SpirvMemorySemantics::ImageMemory;
				break;

			case Ast::IntrinsicType::MemoryBarrierWorkgroup:
				scope = SpirvScope::Workgroup;
				semantics |= SpirvMemorySemantics::WorkgroupMemory;
				break;

			default:
				NAZARA_UNREACHABLE();
		}

		std::uint32_t scopeId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(scope));
		std::uint32_t semanticsId = m_writer.RegisterSingleConstant(static_cast<std::uint32_t>(semantics));

		HandleSourceLocation(node.sourceLocation);

		m_currentBlock->Append(SpirvOp::OpMemoryBarrier, scopeId, semanticsId);

		PushResultId(m_writer.GetTypeId(Ast::NoType{}));
	}

	void SpirvAstVisitor::BuildSelectIntrinsic(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 3)
			throw std::runtime_error("ArraySize intrinsic: unexpected parameter count");

		std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));

		std::array<std::uint32_t, 3> parameterIds;
		for (std::size_t i = 0; i < node.parameters.size(); ++i)
			parameterIds[i] = EvaluateExpression(*node.parameters[i]);

		const Ast::ExpressionType& condType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));
		const Ast::ExpressionType& paramType = ResolveAlias(EnsureExpressionType(*node.parameters[1]));
		assert(paramType == ResolveAlias(EnsureExpressionType(*node.parameters[2])));

		HandleSourceLocation(node.sourceLocation);

		// OpSelect cannot select parameters using a single boolean before SPIR-V 1.4
		if (!m_writer.IsVersionGreaterOrEqual(1, 4) && IsVectorType(paramType) && !IsVectorType(condType))
		{
			const Ast::VectorType& paramVec = std::get<Ast::VectorType>(paramType);
			Ast::VectorType condVec{ paramVec.componentCount, Ast::PrimitiveType::Boolean };

			std::uint32_t condVecId = m_writer.RegisterType(condVec);

			std::uint32_t bVecId = m_writer.AllocateResultId();

			m_currentBlock->AppendVariadic(SpirvOp::OpCompositeConstruct, [&](const auto& appender)
			{
				appender(condVecId);
				appender(bVecId);

				for (std::size_t i = 0; i < paramVec.componentCount; ++i)
					appender(parameterIds[0]);
			});

			parameterIds[0] = bVecId;
		}

		std::uint32_t resultId = m_writer.AllocateResultId();

		m_currentBlock->AppendVariadic(SpirvOp::OpSelect, [&](auto&& append)
		{
			append(resultTypeId);
			append(resultId);

			for (std::uint32_t parameterId : parameterIds)
				append(parameterId);
		});

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildTextureFetchIntrinsic(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 3)
			throw std::runtime_error("textureFetch intrinsic: unexpected parameter count");

		std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));

		std::uint32_t sampledImageId = EvaluateExpression(*node.parameters[0]);
		std::uint32_t coordinatesId = EvaluateExpression(*node.parameters[1]);
		std::uint32_t lodId = EvaluateExpression(*node.parameters[2]);

		std::uint32_t imageId = ExtractImage(*node.parameters[0], sampledImageId);

		HandleSourceLocation(node.sourceLocation);

		std::uint32_t resultId = m_writer.AllocateResultId();

		m_currentBlock->AppendVariadic(SpirvOp::OpImageFetch, [&](auto&& append)
		{
			append(resultTypeId);
			append(resultId);
			append(imageId);
			append(coordinatesId);
			append(SpirvImageOperands::Lod);
			append(lodId);
		});

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildTextureQuerySizeLodIntrinsic(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 2)
			throw std::runtime_error("textureQuerySizeLod intrinsic: unexpected parameter count");

		std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));

		std::uint32_t sampledImageId = EvaluateExpression(*node.parameters[0]);
		std::uint32_t lodId = EvaluateExpression(*node.parameters[1]);

		std::uint32_t imageId = ExtractImage(*node.parameters[0], sampledImageId);

		HandleSourceLocation(node.sourceLocation);

		std::uint32_t resultId = m_writer.AllocateResultId();
		m_currentBlock->Append(SpirvOp::OpImageQuerySizeLod, resultTypeId, resultId, imageId, lodId);

		PushResultId(resultId);
	}

	void SpirvAstVisitor::BuildTextureSampleIntrinsic(const Ast::IntrinsicExpression& node)
	{
		struct SamplingData
		{
			SpirvOp op;
			int depthParam;
			int lodParam;
			int offsetParam;
			int ddxParam;
			int ddyParam;
		};

		constexpr auto s_samplingData = frozen::make_unordered_map<Ast::IntrinsicType, SamplingData>({
			{ Ast::IntrinsicType::TextureSampleExplicitLod, { SpirvOp::OpImageSampleExplicitLod, -1, 2, -1, -1, -1 } },
			{ Ast::IntrinsicType::TextureSampleExplicitLodOffset, { SpirvOp::OpImageSampleExplicitLod, -1, 2, 3, -1, -1 } },
			{ Ast::IntrinsicType::TextureSampleGrad, { SpirvOp::OpImageSampleExplicitLod, -1, -1, -1, 2, 3 } },
			{ Ast::IntrinsicType::TextureSampleGradOffset, { SpirvOp::OpImageSampleExplicitLod, -1, -1, 4, 2, 3 } },
			{ Ast::IntrinsicType::TextureSampleImplicitLod, { SpirvOp::OpImageSampleImplicitLod, -1, -1, -1, -1, -1 } },
			{ Ast::IntrinsicType::TextureSampleImplicitLodOffset, { SpirvOp::OpImageSampleImplicitLod, -1, -1, 2, -1, -1 } },
			{ Ast::IntrinsicType::TextureSampleImplicitLodDepthComp, { SpirvOp::OpImageSampleDrefImplicitLod, 2, -1, -1, -1, -1 } }
		});

		auto it = s_samplingData.find(node.intrinsic);
		NazaraAssert(it != s_samplingData.end());

		const auto& samplingData = it->second;

		std::uint32_t resultTypeId = m_writer.GetTypeId(ResolveAlias(EnsureExpressionType(node)));

		constexpr std::uint32_t InvalidValue = Nz::MaxValue();

		std::uint32_t samplerId = EvaluateExpression(*node.parameters[0]);
		std::uint32_t coordinatesId = EvaluateExpression(*node.parameters[1]);
		std::uint32_t depthId = samplingData.depthParam >= 0 ? EvaluateExpression(*node.parameters[samplingData.depthParam]) : InvalidValue;
		std::uint32_t lodId = samplingData.lodParam >= 0 ? EvaluateExpression(*node.parameters[samplingData.lodParam]) : InvalidValue;
		std::uint32_t ddxId = samplingData.ddxParam >= 0 ? EvaluateExpression(*node.parameters[samplingData.ddxParam]) : InvalidValue;
		std::uint32_t ddyId = samplingData.ddyParam >= 0 ? EvaluateExpression(*node.parameters[samplingData.ddyParam]) : InvalidValue;

		std::uint32_t offsetId = InvalidValue;
		if (samplingData.offsetParam >= 0)
		{
			auto& exprPtr = *node.parameters[samplingData.offsetParam];
			if (exprPtr.GetType() != Ast::NodeType::ConstantValueExpression)
				throw std::runtime_error("texture sample offset parameter must a constant value");

			offsetId = m_writer.RegisterSingleConstant(Nz::SafeCast<Ast::ConstantValueExpression&>(exprPtr).value);
		}

		HandleSourceLocation(node.sourceLocation);

		std::uint32_t resultId = m_writer.AllocateResultId();

		m_currentBlock->AppendVariadic(samplingData.op, [&](auto&& append)
		{
			append(resultTypeId);
			append(resultId);
			append(samplerId);
			append(coordinatesId);

			if (depthId != InvalidValue)
				append(depthId);

			Nz::Flags<SpirvImageOperands> operandFlags;
			if (lodId != InvalidValue)
				operandFlags |= SpirvImageOperands::Lod;

			if (ddxId != InvalidValue && ddyId != InvalidValue)
				operandFlags |= SpirvImageOperands::Grad;

			if (offsetId != InvalidValue)
				operandFlags |= SpirvImageOperands::ConstOffset;

			if (operandFlags != 0)
				append(static_cast<std::uint32_t>(operandFlags));

			// Order matters for values (smaller bits appear first)
			if (lodId != InvalidValue) //< lod (2)
				append(lodId);

			if (ddxId != InvalidValue && ddyId != InvalidValue) //< grad (4)
			{
				append(ddxId);
				append(ddyId);
			}

			if (offsetId != InvalidValue) //< offset (8)
				append(offsetId);
		});

		PushResultId(resultId);
	}

	SpirvGlslStd450Op SpirvAstVisitor::SelectAbs(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 1)
			throw std::runtime_error("abs intrinsic: unexpected parameter count");

		const Ast::ExpressionType& parameterType = ResolveAlias(EnsureExpressionType(*node.parameters[0]));

		Ast::PrimitiveType basicType;
		if (IsPrimitiveType(parameterType))
			basicType = std::get<Ast::PrimitiveType>(parameterType);
		else if (IsVectorType(parameterType))
			basicType = std::get<Ast::VectorType>(parameterType).type;
		else
			throw std::runtime_error("unexpected expression type");

		switch (basicType)
		{
			case Ast::PrimitiveType::Float32:
			case Ast::PrimitiveType::Float64:
				return SpirvGlslStd450Op::FAbs;

			case Ast::PrimitiveType::Int32:
				return SpirvGlslStd450Op::SAbs;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::String:
			case Ast::PrimitiveType::UInt32:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				break;
		}

		throw std::runtime_error("unexpected type " + ToString(basicType) + " for abs intrinsic");
	}

	SpirvGlslStd450Op SpirvAstVisitor::SelectClamp(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 3)
			throw std::runtime_error("clamp intrinsic: unexpected parameter count");

		const Ast::ExpressionType& parameterType = EnsureExpressionType(*node.parameters[0]);

		Ast::PrimitiveType basicType;
		if (IsPrimitiveType(parameterType))
			basicType = std::get<Ast::PrimitiveType>(parameterType);
		else if (IsVectorType(parameterType))
			basicType = std::get<Ast::VectorType>(parameterType).type;
		else
			throw std::runtime_error("unexpected expression type");

		switch (basicType)
		{
			case Ast::PrimitiveType::Float32:
			case Ast::PrimitiveType::Float64:
				return SpirvGlslStd450Op::FClamp;

			case Ast::PrimitiveType::Int32:
				return SpirvGlslStd450Op::SClamp;

			case Ast::PrimitiveType::UInt32:
				return SpirvGlslStd450Op::UClamp;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::String:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				break;
		}

		throw std::runtime_error("unexpected type " + ToString(basicType) + " for clamp intrinsic");
	}

	SpirvGlslStd450Op SpirvAstVisitor::SelectLerp(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 3)
			throw std::runtime_error("lerp intrinsic: unexpected parameter count");

		const Ast::ExpressionType& parameterType = EnsureExpressionType(*node.parameters[0]);

		Ast::PrimitiveType basicType;
		if (IsPrimitiveType(parameterType))
			basicType = std::get<Ast::PrimitiveType>(parameterType);
		else if (IsVectorType(parameterType))
			basicType = std::get<Ast::VectorType>(parameterType).type;
		else
			throw std::runtime_error("unexpected expression type");

		switch (basicType)
		{
			case Ast::PrimitiveType::Float32:
			case Ast::PrimitiveType::Float64:
				return SpirvGlslStd450Op::FMix;

			case Ast::PrimitiveType::Int32:
				return SpirvGlslStd450Op::IMix;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::String:
			case Ast::PrimitiveType::UInt32:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				break;
		}

		throw std::runtime_error(fmt::format("unexpected type {} for lerp intrinsic", ToString(basicType)));
	}

	SpirvGlslStd450Op SpirvAstVisitor::SelectMaxMin(const Ast::IntrinsicExpression& node)
	{
		assert(node.intrinsic == Ast::IntrinsicType::Max || node.intrinsic == Ast::IntrinsicType::Min);
		bool isMax = (node.intrinsic == Ast::IntrinsicType::Max);

		if (node.parameters.size() != 2)
			throw std::runtime_error("max/min intrinsic: unexpected parameter count");

		const Ast::ExpressionType& parameterType = EnsureExpressionType(*node.parameters[0]);

		Ast::PrimitiveType basicType;
		if (IsPrimitiveType(parameterType))
			basicType = std::get<Ast::PrimitiveType>(parameterType);
		else if (IsVectorType(parameterType))
			basicType = std::get<Ast::VectorType>(parameterType).type;
		else
			throw std::runtime_error("unexpected expression type");

		switch (basicType)
		{
			case Ast::PrimitiveType::Float32:
			case Ast::PrimitiveType::Float64:
				return (isMax) ? SpirvGlslStd450Op::FMax : SpirvGlslStd450Op::FMin;

			case Ast::PrimitiveType::Int32:
				return (isMax) ? SpirvGlslStd450Op::SMax : SpirvGlslStd450Op::SMin;

			case Ast::PrimitiveType::UInt32:
				return (isMax) ? SpirvGlslStd450Op::UMax : SpirvGlslStd450Op::UMin;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::String:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				break;
		}

		throw std::runtime_error(fmt::format("unexpected type {} for max/min intrinsic", ToString(basicType)));
	}

	SpirvGlslStd450Op SpirvAstVisitor::SelectSign(const Ast::IntrinsicExpression& node)
	{
		if (node.parameters.size() != 1)
			throw std::runtime_error("sign intrinsic: unexpected parameter count");

		const Ast::ExpressionType& parameterType = EnsureExpressionType(*node.parameters[0]);

		Ast::PrimitiveType basicType;
		if (IsPrimitiveType(parameterType))
			basicType = std::get<Ast::PrimitiveType>(parameterType);
		else if (IsVectorType(parameterType))
			basicType = std::get<Ast::VectorType>(parameterType).type;
		else
			throw std::runtime_error("unexpected expression type");

		switch (basicType)
		{
			case Ast::PrimitiveType::Float32:
			case Ast::PrimitiveType::Float64:
				return SpirvGlslStd450Op::FSign;

			case Ast::PrimitiveType::Int32:
				return SpirvGlslStd450Op::SSign;

			case Ast::PrimitiveType::Boolean:
			case Ast::PrimitiveType::String:
			case Ast::PrimitiveType::UInt32:
			case Ast::PrimitiveType::FloatLiteral:
			case Ast::PrimitiveType::IntLiteral:
				break;
		}

		throw std::runtime_error(fmt::format("unexpected type {} for sign intrinsic", ToString(basicType)));
	}

	std::uint32_t SpirvAstVisitor::ExtractImage(const Ast::Expression& samplerExpr, std::uint32_t sampledImageId)
	{
		// Retrieves the image of a sampled image (OpImageFetch and OpImageQuery* don't operate on sampled images)
		const Ast::ExpressionType& samplerType = ResolveAlias(EnsureExpressionType(samplerExpr));
		if (!IsSamplerType(samplerType))
			throw std::runtime_error("expected a sampler expression");

		SpirvConstantCache::TypePtr sampledImageType = m_writer.BuildType(samplerType);
		std::uint32_t imageTypeId = m_writer.GetTypeId(*std::get<SpirvConstantCache::SampledImage>(sampledImageType->type).image);

		std::uint32_t imageId = m_writer.AllocateResultId();
		m_currentBlock->Append(SpirvOp::OpImage, imageTypeId, imageId, sampledImageId);

		return imageId;
	}

	void SpirvAstVisitor::HandleSourceLocation(const SourceLocation& sourceLocation)
	{
		if (!m_writer.HasDebugInfo(DebugLevel::Regular))
			return;

		if (!sourceLocation.IsValid() || !sourceLocation.file)
			return;

		if (m_lastLocation.file == sourceLocation.file && m_lastLocation.startLine == sourceLocation.startLine && m_lastLocation.startColumn == sourceLocation.startColumn)
			return;

		std::uint32_t fileId = m_writer.GetSourceFileId(sourceLocation.file);

		if (m_currentBlock)
			m_currentBlock->Append(SpirvOp::OpLine, fileId, sourceLocation.startLine, sourceLocation.startColumn);
		else
			m_instructions.Append(SpirvOp::OpLine, fileId, sourceLocation.startLine, sourceLocation.startColumn);

		m_lastLocation = sourceLocation;
	}

	void SpirvAstVisitor::HandleStatementList(const std::vector<Ast::StatementPtr>& statements)
	{
		for (auto& statement : statements)
		{
			statement->Visit(*this);

			if (m_currentBlock && m_currentBlock->IsTerminated())
				return; //< stop processing statement after a termination instruction (discard/return)
		}
	}

	void SpirvAstVisitor::PushResultId(std::uint32_t value)
	{
		m_resultIds.push_back(value);
	}

	std::uint32_t SpirvAstVisitor::PopResultId()
	{
		if (m_resultIds.empty())
			throw std::runtime_error("invalid operation");

		std::uint32_t resultId = m_resultIds.back();
		m_resultIds.pop_back();

		return resultId;
	}

	void SpirvAstVisitor::ResetSourceLocation()
	{
		if (!m_writer.HasDebugInfo(DebugLevel::Regular))
			return;

		if (!m_lastLocation.IsValid())
			return;

		assert(m_currentBlock);
		m_currentBlock->Append(SpirvOp::OpNoLine);

		m_lastLocation = SourceLocation{};
	}
}
