#ifndef HD2LIMITS_HH
#define HD2LIMITS_HH

#include "radiolimits.hh"

/** Implements the configuration limits for the Ailunce HD2.
 * @ingroup hd2 */
class HD2Limits : public RadioLimits
{
  Q_OBJECT

public:
  /** Constructor. */
  explicit HD2Limits(QObject *parent=nullptr);
};

#endif // HD2LIMITS_HH
