from buildbot.test.steps import TestBuildStepMixin


class BuildStepMixin(TestBuildStepMixin):
    def setup_test_build_step(self, *args, **kwargs):
        # Expectations may be registered before setup_step() is called.
        self._step_has_started = False
        return super().setup_test_build_step(*args, **kwargs)

    def run_step(self):
        # Buildbot can finish checking expectations before run_step() returns.
        self._step_has_started = True
        return super().run_step()

    def _assert_step_not_started(self, method):
        if self._step_has_started:
            self.fail(
                f'{method}() must be called before run_step(). '
                'Expectations registered afterwards may never be checked.'
            )

    def expect_property(self, *args, **kwargs):
        self._assert_step_not_started('expect_property')
        return super().expect_property(*args, **kwargs)

    def expect_no_property(self, *args, **kwargs):
        self._assert_step_not_started('expect_no_property')
        return super().expect_no_property(*args, **kwargs)

    def expect_outcome(self, *args, **kwargs):
        self._assert_step_not_started('expect_outcome')
        return super().expect_outcome(*args, **kwargs)

    def expect_log_file(self, *args, **kwargs):
        self._assert_step_not_started('expect_log_file')
        return super().expect_log_file(*args, **kwargs)

    def expect_hidden(self, *args, **kwargs):
        self._assert_step_not_started('expect_hidden')
        return super().expect_hidden(*args, **kwargs)

    def expect_build_data(self, *args, **kwargs):
        self._assert_step_not_started('expect_build_data')
        return super().expect_build_data(*args, **kwargs)
