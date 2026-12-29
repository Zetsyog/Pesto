# Keep instrumentation on PESTO's own targets; external polyhedral libraries retain their configured
# build flags and C++ ABI.
option(PESTO_ENABLE_SANITIZERS
	   "Instrument PESTO with AddressSanitizer and UndefinedBehaviorSanitizer" OFF
)

foreach(pesto_checked_target IN ITEMS pesto pesto-cli pesto_gtest pesto_header_check)
	if(NOT TARGET ${pesto_checked_target})
		continue() # not built (PESTO_BUILD_LIB, PESTO_BUILD_CLI, PESTO_BUILD_TESTS)
	endif()
	# Warnings for pesto's own code only (not the fetched dependencies, nor a parent project).
	# -Werror=undef: a PESTO_HAS_* macro read before pesto/config.hpp would silently be 0.
	target_compile_options(${pesto_checked_target} PRIVATE -Wall -Wextra -Werror=undef)
	target_compile_definitions(
		${pesto_checked_target} PRIVATE $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>
	)
	if(PESTO_ENABLE_SANITIZERS)
		if(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" OR NOT CMAKE_CXX_COMPILER_ID MATCHES
														  "GNU|Clang"
		)
			message(FATAL_ERROR "PESTO_ENABLE_SANITIZERS requires GCC or Clang")
		endif()
		target_compile_definitions(${pesto_checked_target} PRIVATE _GLIBCXX_ASSERTIONS)
		target_compile_options(
			${pesto_checked_target} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all
											-fno-omit-frame-pointer -UNDEBUG
		)
		# Static runtimes: a dynamic libasan must be the first DSO loaded, which an LD_PRELOAD or
		# the environment can break ("ASan runtime does not come first").
		target_link_options(
			${pesto_checked_target} PRIVATE -fsanitize=address,undefined
			"$<$<CXX_COMPILER_ID:GNU>:-static-libasan;-static-libubsan>"
			$<$<CXX_COMPILER_ID:Clang>:-static-libsan>
		)
	endif()
endforeach()
