// SPDX-License-Identifier: GPL-2.0
/*
 * APEX tuner: adaptive EEVDF slice + atomic scheduler profiles.
 *
 * The adaptive governor watches the average runqueue depth and the maximum
 * thermal pressure, then moves sched_base_slice inside [slice_min_ns,
 * slice_max_ns]. Light load gets a shorter slice (latency), heavy or hot
 * load gets a longer one (throughput, fewer context switches, less heat).
 *
 * Profiles are scheduler presets applied from one sysfs write. Userspace
 * (the APEX-Tuner module) owns the non-scheduler knobs (VM, I/O, TCP, ZRAM).
 *
 * Interface: /sys/kernel/apex/{profile,adaptive,slice_min_ns,slice_max_ns,
 * stats,features,version}
 */

#include <linux/sched/cputime.h>

#include "sched.h"

#include <linux/cpumask.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/kobject.h>
#include <linux/kstrtox.h>
#include <linux/minmax.h>
#include <linux/mutex.h>
#include <linux/printk.h>
#include <linux/sched/topology.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>

#define APEX_SLICE_FLOOR_NS	100000U
#define APEX_SLICE_CEIL_NS	10000000U
#define APEX_LOAD_SCALE		4U
#define APEX_TICK_ACTIVE_MS	250
#define APEX_TICK_IDLE_MS	1000

enum apex_profile_id {
	APEX_PROFILE_STOCK,
	APEX_PROFILE_BALANCED,
	APEX_PROFILE_PERFORMANCE,
	APEX_PROFILE_BATTERY,
	APEX_PROFILE_GAME,
	APEX_PROFILE_COUNT,
};

struct apex_profile {
	const char *name;
	bool adaptive;
	unsigned int min_ns;
	unsigned int max_ns;
	unsigned int base_ns;		/* 0: stock base slice */
	unsigned int migration_ns;	/* 0: stock migration cost */
	unsigned int nr_migrate;	/* 0: stock nr_migrate */
};

/*
 * The adaptive ranges sit around the stock 8-CPU slice (0.7 ms * ilog2
 * scaling = 2.8 ms at HZ=250). Balanced can go below stock for latency and
 * above it for throughput; battery stays high; game is fixed and short.
 */
static const struct apex_profile apex_profiles[APEX_PROFILE_COUNT] = {
	[APEX_PROFILE_STOCK] = {
		.name = "stock",
	},
	[APEX_PROFILE_BALANCED] = {
		.name = "balanced",
		.adaptive = true,
		.min_ns = 1000000U,
		.max_ns = 3000000U,
		.migration_ns = 500000U,
		.nr_migrate = 32U,
	},
	[APEX_PROFILE_PERFORMANCE] = {
		.name = "performance",
		.adaptive = true,
		.min_ns = 700000U,
		.max_ns = 2000000U,
		.migration_ns = 250000U,
		.nr_migrate = 32U,
	},
	[APEX_PROFILE_BATTERY] = {
		.name = "battery",
		.adaptive = true,
		.min_ns = 2000000U,
		.max_ns = 5000000U,
		.migration_ns = 1000000U,
		.nr_migrate = 16U,
	},
	[APEX_PROFILE_GAME] = {
		.name = "game",
		.adaptive = false,
		.base_ns = 2000000U,
		.migration_ns = 250000U,
		.nr_migrate = 32U,
	},
};

static struct kobject *apex_kobj;
static DEFINE_MUTEX(apex_lock);
static enum apex_profile_id apex_current = APEX_PROFILE_STOCK;
static bool apex_adaptive;
static unsigned int apex_min_ns;
static unsigned int apex_max_ns;
static unsigned int apex_smooth;
static unsigned int apex_last_load;
static unsigned long apex_last_thermal;
static unsigned int apex_last_slice;
static u64 apex_updates;
static unsigned int apex_stock_base_ns;
static unsigned int apex_stock_migration_ns;
static unsigned int apex_stock_nr_migrate;
static struct delayed_work apex_work;

static unsigned int apex_read_load(void)
{
	unsigned int total = 0;
	unsigned int cpus = 0;
	int cpu;

	for_each_online_cpu(cpu) {
		total += READ_ONCE(cpu_rq(cpu)->nr_running);
		cpus++;
	}

	return cpus ? total / cpus : 0;
}

static unsigned long apex_read_thermal(void)
{
#ifdef CONFIG_SCHED_THERMAL_PRESSURE
	unsigned long peak = 0;
	int cpu;

	for_each_online_cpu(cpu) {
		unsigned long tp = arch_scale_thermal_pressure(cpu);

		if (tp > peak)
			peak = tp;
	}

	return peak;
#else
	return 0;
#endif
}

static void apex_tick(bool force)
{
	unsigned int load, min_ns, max_ns, range, target;
	unsigned long thermal;
	bool adaptive;

	mutex_lock(&apex_lock);
	adaptive = apex_adaptive;
	min_ns = apex_min_ns;
	max_ns = apex_max_ns;
	mutex_unlock(&apex_lock);

	load = apex_read_load();
	thermal = apex_read_thermal();
	apex_last_load = load;
	apex_last_thermal = thermal;

	if (!adaptive) {
		apex_last_slice = READ_ONCE(sysctl_sched_base_slice);
		return;
	}

	range = max_ns > min_ns ? max_ns - min_ns : 0;
	target = min_ns;

	if (range) {
		unsigned int load_factor;
		unsigned int thermal_factor;

		load_factor = min_t(unsigned int,
				    load * 1024U / APEX_LOAD_SCALE, 1024U);
		target = min_ns + range * load_factor / 1024U;

		/* Hot CPUs: lean towards the longer slice, at most 25% of range. */
		thermal_factor = thermal > 512 ? 512U : (unsigned int)thermal;
		target += (unsigned int)((unsigned long)range *
					 thermal_factor / 2048UL);

		target = clamp(target, min_ns, max_ns);
	}

	if (!apex_smooth)
		apex_smooth = target;
	else
		apex_smooth = (apex_smooth * 7U + target) / 8U;

	target = clamp(apex_smooth, min_ns, max_ns);

	WRITE_ONCE(sysctl_sched_base_slice, target);
	apex_last_slice = target;
	apex_updates++;

	(void)force;
}

static void apex_work_fn(struct work_struct *work)
{
	bool adaptive;
	unsigned long delay;

	apex_tick(false);

	mutex_lock(&apex_lock);
	adaptive = apex_adaptive;
	mutex_unlock(&apex_lock);

	delay = msecs_to_jiffies(adaptive ? APEX_TICK_ACTIVE_MS
					  : APEX_TICK_IDLE_MS);
	queue_delayed_work(system_wq, &apex_work, delay);
}

static void apex_apply_profile(enum apex_profile_id id)
{
	const struct apex_profile *p = &apex_profiles[id];

	lockdep_assert_held(&apex_lock);

	apex_current = id;
	apex_adaptive = p->adaptive;
	apex_min_ns = p->min_ns ? p->min_ns : apex_stock_base_ns;
	apex_max_ns = p->max_ns ? p->max_ns : apex_stock_base_ns;
	if (apex_min_ns > apex_max_ns)
		swap(apex_min_ns, apex_max_ns);
	apex_smooth = 0;

#ifdef CONFIG_SCHED_DEBUG
	WRITE_ONCE(sysctl_sched_migration_cost,
		   p->migration_ns ? p->migration_ns : apex_stock_migration_ns);
	WRITE_ONCE(sysctl_sched_nr_migrate,
		   p->nr_migrate ? p->nr_migrate : apex_stock_nr_migrate);
#endif

	if (!p->adaptive)
		WRITE_ONCE(sysctl_sched_base_slice,
			   p->base_ns ? p->base_ns : apex_stock_base_ns);
}

/* ---------------------------------------------------------------- sysfs */

static ssize_t profile_show(struct kobject *kobj, struct kobj_attribute *attr,
			    char *buf)
{
	return sysfs_emit(buf, "%s\n",
			  apex_profiles[READ_ONCE(apex_current)].name);
}

static ssize_t profile_store(struct kobject *kobj, struct kobj_attribute *attr,
			     const char *buf, size_t count)
{
	char name[16];
	int i;

	if (count >= sizeof(name))
		return -EINVAL;
	if (strscpy(name, buf, sizeof(name)) < 0)
		return -EINVAL;
	strim(name);

	for (i = 0; i < APEX_PROFILE_COUNT; i++) {
		if (!sysfs_streq(name, apex_profiles[i].name))
			continue;

		mutex_lock(&apex_lock);
		apex_apply_profile(i);
		mutex_unlock(&apex_lock);
		apex_tick(true);
		return count;
	}

	return -EINVAL;
}

static ssize_t adaptive_show(struct kobject *kobj, struct kobj_attribute *attr,
			     char *buf)
{
	return sysfs_emit(buf, "%u\n", READ_ONCE(apex_adaptive) ? 1U : 0U);
}

static ssize_t adaptive_store(struct kobject *kobj, struct kobj_attribute *attr,
			      const char *buf, size_t count)
{
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val > 1)
		return -EINVAL;

	mutex_lock(&apex_lock);
	apex_adaptive = val;
	if (val) {
		if (!apex_min_ns || !apex_max_ns) {
			apex_min_ns = 1000000U;
			apex_max_ns = 3000000U;
		}
		if (apex_min_ns > apex_max_ns)
			swap(apex_min_ns, apex_max_ns);
	}
	apex_smooth = 0;
	mutex_unlock(&apex_lock);

	apex_tick(true);
	return count;
}

static ssize_t slice_min_ns_show(struct kobject *kobj,
				 struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%u\n", READ_ONCE(apex_min_ns));
}

static ssize_t slice_min_ns_store(struct kobject *kobj,
				  struct kobj_attribute *attr,
				  const char *buf, size_t count)
{
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val < APEX_SLICE_FLOOR_NS || val > APEX_SLICE_CEIL_NS)
		return -EINVAL;

	mutex_lock(&apex_lock);
	if (val > apex_max_ns) {
		mutex_unlock(&apex_lock);
		return -EINVAL;
	}
	apex_min_ns = val;
	apex_smooth = 0;
	mutex_unlock(&apex_lock);

	apex_tick(true);
	return count;
}

static ssize_t slice_max_ns_show(struct kobject *kobj,
				 struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%u\n", READ_ONCE(apex_max_ns));
}

static ssize_t slice_max_ns_store(struct kobject *kobj,
				  struct kobj_attribute *attr,
				  const char *buf, size_t count)
{
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val < APEX_SLICE_FLOOR_NS || val > APEX_SLICE_CEIL_NS)
		return -EINVAL;

	mutex_lock(&apex_lock);
	if (val < apex_min_ns) {
		mutex_unlock(&apex_lock);
		return -EINVAL;
	}
	apex_max_ns = val;
	apex_smooth = 0;
	mutex_unlock(&apex_lock);

	apex_tick(true);
	return count;
}

static ssize_t base_slice_ns_show(struct kobject *kobj,
				  struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%u\n", READ_ONCE(sysctl_sched_base_slice));
}

static ssize_t base_slice_ns_store(struct kobject *kobj,
				   struct kobj_attribute *attr,
				   const char *buf, size_t count)
{
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val < APEX_SLICE_FLOOR_NS || val > APEX_SLICE_CEIL_NS)
		return -EINVAL;

	mutex_lock(&apex_lock);
	/* A manual slice wins over the governor; stop it from overwriting. */
	apex_adaptive = false;
	apex_smooth = 0;
	WRITE_ONCE(sysctl_sched_base_slice, val);
	mutex_unlock(&apex_lock);

	return count;
}

static ssize_t migration_cost_ns_show(struct kobject *kobj,
				      struct kobj_attribute *attr, char *buf)
{
#ifdef CONFIG_SCHED_DEBUG
	return sysfs_emit(buf, "%u\n", READ_ONCE(sysctl_sched_migration_cost));
#else
	return sysfs_emit(buf, "%u\n", apex_stock_migration_ns);
#endif
}

static ssize_t migration_cost_ns_store(struct kobject *kobj,
				       struct kobj_attribute *attr,
				       const char *buf, size_t count)
{
#ifdef CONFIG_SCHED_DEBUG
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val > 10000000U)
		return -EINVAL;

	WRITE_ONCE(sysctl_sched_migration_cost, val);
	return count;
#else
	return -EOPNOTSUPP;
#endif
}

static ssize_t nr_migrate_show(struct kobject *kobj,
			       struct kobj_attribute *attr, char *buf)
{
#ifdef CONFIG_SCHED_DEBUG
	return sysfs_emit(buf, "%u\n", READ_ONCE(sysctl_sched_nr_migrate));
#else
	return sysfs_emit(buf, "%u\n", apex_stock_nr_migrate);
#endif
}

static ssize_t nr_migrate_store(struct kobject *kobj,
				struct kobj_attribute *attr,
				const char *buf, size_t count)
{
#ifdef CONFIG_SCHED_DEBUG
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val < 1U || val > 32U)
		return -EINVAL;

	WRITE_ONCE(sysctl_sched_nr_migrate, val);
	return count;
#else
	return -EOPNOTSUPP;
#endif
}

static ssize_t stats_show(struct kobject *kobj, struct kobj_attribute *attr,
			  char *buf)
{
	unsigned int base = READ_ONCE(sysctl_sched_base_slice);
	unsigned int min_ns, max_ns, load, last_slice;
	unsigned long thermal;
	u64 updates;
#ifdef CONFIG_SCHED_DEBUG
	unsigned int migration = READ_ONCE(sysctl_sched_migration_cost);
	unsigned int nr_migrate = READ_ONCE(sysctl_sched_nr_migrate);
#else
	unsigned int migration = apex_stock_migration_ns;
	unsigned int nr_migrate = apex_stock_nr_migrate;
#endif

	mutex_lock(&apex_lock);
	min_ns = apex_min_ns;
	max_ns = apex_max_ns;
	load = apex_last_load;
	thermal = apex_last_thermal;
	last_slice = apex_last_slice;
	updates = apex_updates;
	mutex_unlock(&apex_lock);

	return sysfs_emit(buf,
			  "profile=%s\n"
			  "adaptive=%u\n"
			  "base_slice_ns=%u\n"
			  "slice_min_ns=%u\n"
			  "slice_max_ns=%u\n"
			  "migration_cost_ns=%u\n"
			  "nr_migrate=%u\n"
			  "load_avg=%u\n"
			  "thermal=%lu\n"
			  "last_slice_ns=%u\n"
			  "updates=%llu\n",
			  apex_profiles[READ_ONCE(apex_current)].name,
			  READ_ONCE(apex_adaptive) ? 1U : 0U,
			  base, min_ns, max_ns, migration, nr_migrate,
			  load, thermal, last_slice, updates);
}

static ssize_t features_show(struct kobject *kobj, struct kobj_attribute *attr,
			     char *buf)
{
	return sysfs_emit(buf,
			  "adaptive_slice=1\n"
			  "profiles=stock,balanced,performance,battery,game\n"
			  "adios=%d\n"
			  "bore=%d\n"
			  "walt=%d\n"
			  "ntsync=%d\n"
			  "kernelsu=%d\n"
			  "susfs=%d\n",
			  IS_ENABLED(CONFIG_MQ_IOSCHED_ADIOS),
			  IS_ENABLED(CONFIG_SCHED_BORE),
			  IS_ENABLED(CONFIG_SCHED_WALT),
			  IS_ENABLED(CONFIG_NTSYNC),
			  IS_ENABLED(CONFIG_KSU),
			  IS_ENABLED(CONFIG_KSU_SUSFS));
}

static ssize_t version_show(struct kobject *kobj, struct kobj_attribute *attr,
			    char *buf)
{
	return sysfs_emit(buf, "1.0\n");
}

static struct kobj_attribute profile_attr = __ATTR_RW(profile);
static struct kobj_attribute adaptive_attr = __ATTR_RW(adaptive);
static struct kobj_attribute slice_min_attr = __ATTR_RW(slice_min_ns);
static struct kobj_attribute slice_max_attr = __ATTR_RW(slice_max_ns);
static struct kobj_attribute base_slice_attr = __ATTR_RW(base_slice_ns);
static struct kobj_attribute migration_attr = __ATTR_RW(migration_cost_ns);
static struct kobj_attribute nr_migrate_attr = __ATTR_RW(nr_migrate);
static struct kobj_attribute stats_attr = __ATTR_RO(stats);
static struct kobj_attribute features_attr = __ATTR_RO(features);
static struct kobj_attribute version_attr = __ATTR_RO(version);

static struct attribute *apex_attrs[] = {
	&profile_attr.attr,
	&adaptive_attr.attr,
	&slice_min_attr.attr,
	&slice_max_attr.attr,
	&base_slice_attr.attr,
	&migration_attr.attr,
	&nr_migrate_attr.attr,
	&stats_attr.attr,
	&features_attr.attr,
	&version_attr.attr,
	NULL,
};

static const struct attribute_group apex_group = {
	.attrs = apex_attrs,
};

static int __init apex_tuner_init(void)
{
	int ret;

	apex_stock_base_ns = READ_ONCE(sysctl_sched_base_slice);
#ifdef CONFIG_SCHED_DEBUG
	apex_stock_migration_ns = READ_ONCE(sysctl_sched_migration_cost);
	apex_stock_nr_migrate = READ_ONCE(sysctl_sched_nr_migrate);
#else
	apex_stock_migration_ns = 500000U;
	apex_stock_nr_migrate = 32U;
#endif
	apex_min_ns = apex_stock_base_ns;
	apex_max_ns = apex_stock_base_ns;
	apex_last_slice = apex_stock_base_ns;

	apex_kobj = kobject_create_and_add("apex", kernel_kobj);
	if (!apex_kobj)
		return -ENOMEM;

	ret = sysfs_create_group(apex_kobj, &apex_group);
	if (ret) {
		kobject_put(apex_kobj);
		return ret;
	}

	INIT_DELAYED_WORK(&apex_work, apex_work_fn);
	queue_delayed_work(system_wq, &apex_work, msecs_to_jiffies(1000));

	pr_info("apex-tuner: ready, stock base slice %u ns\n",
		apex_stock_base_ns);

	return 0;
}
late_initcall(apex_tuner_init);
