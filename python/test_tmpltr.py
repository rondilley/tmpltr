"""Tests for the Python interface, run with: python3 -m unittest"""

import os
import tempfile
import threading
import unittest

import tmpltr

LINE = "Jan 15 10:23:45 web sshd: Failed login from 10.0.0.%d"


class TemplaterTest(unittest.TestCase):

    def setUp(self):
        handle, self.path = tempfile.mkstemp()
        with os.fdopen(handle, "w") as out:
            for number in range(1, 101):
                out.write(LINE % number + "\n")

    def tearDown(self):
        os.unlink(self.path)

    def test_collect(self):
        with tmpltr.Templater(cluster=True) as t:
            self.assertEqual(t.process_line(LINE % 200), tmpltr.NEW)
            t.process_file(self.path)
            t.process_line("one two")
            first, second = t.templates()
            self.assertEqual(first, ("%D %s %s: %s %s %s %i",
                                     "%D web sshd: Failed login from %i", LINE % 200, 101))
            self.assertEqual(second.pattern, "%s %s")
            self.assertEqual((t.line_count, t.template_count), (102, 2))

    def test_no_cluster(self):
        with tmpltr.Templater() as t:
            t.process_line("a b")
            self.assertIsNone(t.templates()[0].clustered)

    def test_match_and_ignore(self):
        lines = []
        with tmpltr.Templater(on_match=lines.append) as t:
            t.match_line(LINE % 9)
            t.process_file(self.path)
            self.assertEqual(t.process_line("a b c"), tmpltr.NO_MATCH)
            self.assertEqual((len(lines), t.match_count), (100, 100))
            self.assertEqual(lines[0], LINE % 1)
        with tmpltr.Templater() as t:
            t.ignore_template("%s %d")
            self.assertEqual(t.process_line("started 5"), tmpltr.IGNORED)

    def test_parse(self):
        with tmpltr.Templater() as t:
            parsed = t.parse("login from 10.1.2.3")
            self.assertEqual(parsed.pattern, "%s %s %i")
            self.assertEqual(parsed.fields[2], ("i", "10.1.2.3"))
            self.assertEqual(t.parse("").fields, [])

    def test_not_utf8(self):
        with tmpltr.Templater() as t:
            t.process_line(b"name \xff\xfe x")
            sample = t.templates()[0].sample
            self.assertEqual(sample.encode("utf-8", "surrogateescape"), b"name \xff\xfe x")

    def test_errors(self):
        with tmpltr.Templater() as t:
            with self.assertRaises(tmpltr.TmpltrError) as caught:
                t.process_file("no such file")
            self.assertIn("no such file", str(caught.exception))
        with self.assertRaises(ValueError):
            t.process_line("closed")
        with self.assertRaises(tmpltr.TmpltrError):
            tmpltr.Templater(cluster_depth=0)

    def test_callbacks(self):
        seen = []
        with tmpltr.Templater(on_progress=lambda n, size: seen.append(n) or n >= 30,
                              progress_interval=10) as t:
            with self.assertRaises(tmpltr.Cancelled):
                t.process_file(self.path)
        # the call comes before the line is counted
        self.assertEqual(seen, [9, 19, 29, 39])
        with tmpltr.Templater(on_match=lambda line: 1 // 0) as t:
            t.match_line(LINE % 9)
            with self.assertRaises(ZeroDivisionError):
                t.process_file(self.path)

    def test_limit(self):
        with tmpltr.Templater(max_templates=1) as t:
            self.assertEqual(t.process_line("hello"), tmpltr.NEW)
            self.assertEqual(t.process_line("hello world"), tmpltr.LIMIT)
            self.assertEqual((t.template_count, t.dropped_count), (1, 1))
        with self.assertRaises(ValueError):
            tmpltr.Templater(max_templates=-1)
        with tmpltr.Templater(max_memory=2000) as t:
            self.assertEqual(t.process_line("hello"), tmpltr.NEW)
            self.assertEqual(t.process_line("." * 3000), tmpltr.LIMIT)
            self.assertEqual(t.dropped_count, 1)
            self.assertTrue(0 < t.memory_used <= 2000)
        with self.assertRaises(ValueError):
            tmpltr.Templater(max_memory=-1)

    def test_threads(self):
        counts = {}

        def work(number):
            with tmpltr.Templater() as t:
                for _ in range(20):
                    t.process_file(self.path)
                for size in range(number):
                    t.process_line("w " * (size + 1))
                counts[number] = (t.line_count, t.template_count)

        threads = [threading.Thread(target=work, args=(n,)) for n in (1, 5, 9)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        self.assertEqual(counts, {n: (2000 + n, 1 + n) for n in (1, 5, 9)})


if __name__ == "__main__":
    unittest.main()
