#pragma once

#include <ostream>

#include <isl/set.h>

namespace pesto::tpz {

class TpzMaxCut {
  public:
	TpzMaxCut();
	~TpzMaxCut();

	void set_domain(__isl_take isl_set *domain);
	void set_tile_size(int t);

	void emit_c(std::ostream &os);

  private:
	/* The original domain */
	isl_set *domain_;
	unsigned int tile_size_;

	__isl_give isl_pw_multi_aff *compute_min_x1(__isl_take isl_set *domain);
};

} // namespace pesto::tpz